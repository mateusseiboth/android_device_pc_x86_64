#!/usr/bin/env python3
"""Build the update and patch packages an installed system applies from the "System updates" app.

  make_update.py update OUT.tar --system SYSTEM_IMG --flavor gapps|microg|none [--kernel BZIMAGE]
                 [--version VERSION] [--bootloader]
  make_update.py patch OUT.tar --name NAME --description TEXT --base SYSTEM_IMG
                 [--file PATH ...] [--remove PATH ...] [--kernel BZIMAGE] [--initrd] [--bootloader] [--version VERSION]
                 [--sign-key DEVELOPER_KEY]
  make_update.py keygen DIR

A package is one tar: manifest.json, manifest.sig (RSA-SHA256 of manifest.json with the builder's Secure
Boot key) and the files the manifest lists (docs/UPDATES.md has the format).

update: the signed kernel, a fresh initrd (pc-init from this tree) and the system image zstd-compressed.
patch: the files given by --file, paths relative to out/target/product/pc_x86_64 (system/vendor/bin/hw/x,
for example), packed in an ext4 overlay image; --kernel adds the signed kernel and the modules the build
installed (system/vendor/lib/modules); --initrd adds a fresh initrd. --bootloader (update or patch) adds
bootloader.tar: shim, MokManager, the GRUB signed now and the builder's key, which pc-installd lays on the ESP. --base is the system image the patch
is made for: its fingerprint is the only one the patch applies to.

Developer mode (docs/UPDATES.md): keygen makes a key pair in DIR (developer.key, readable only by you, and
developer.pub.pem, the file you give System updates > Developer mode). patch --sign-key signs the manifest with that
key instead of the builder's; such a patch is accepted only while developer mode is on with the matching public
key, and may not carry --bootloader. A --kernel still needs Secure Boot keys (make_keys.sh) to be signed.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from datetime import datetime
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOP = HERE.parents[3]
PRODUCT = TOP / 'out/target/product/pc_x86_64'
sys.path.insert(0, str(HERE))
from build_iso import build_initrd, build_install_grub, is_android_sparse, sign  # noqa: E402
sys.path.insert(0, str(HERE.parent / 'secureboot'))
from secureboot import ENROLL_NAME, find_keys_dir, require_keys, require_shim  # noqa: E402

FORMAT = 1
CHUNK = 1 << 20
SIGNING_KEY = 'pc-secureboot.key'
MODULES = 'system/vendor/lib/modules'
OVERLAY_SLACK = 8 << 20
# The installers up to 20261201 refuse an image whose size is an exact multiple of their decoder's
# output buffer (pc-installd's unzstd.c, fixed in PcInstaller df48a0d) as a damaged package. They stay
# in use until everyone has updated: no package may carry such an image.
INSTALLER_BUFFER = 256 << 10
FS_BLOCK = 4 << 10


def describe(path):
    """Size and sha256 of a file."""
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(CHUNK), b''):
            digest.update(block)
    return {'size': path.stat().st_size, 'sha256': digest.hexdigest()}


def read_props(image):
    """The image's /system/build.prop, read without mounting it."""
    out = subprocess.run(['debugfs', '-R', 'cat /system/build.prop', str(image)], capture_output=True,
                         text=True).stdout
    return dict(line.split('=', 1) for line in out.splitlines() if '=' in line and not line.startswith('#'))


def read_build(image):
    """What tells this build apart (ro.system.build.date.utc), and its fingerprint for display: the
    fingerprint is the same for every build of a tree."""
    props = read_props(image)
    build = props.get('ro.system.build.date.utc', '')
    if not build:
        raise SystemExit(f'no ro.system.build.date.utc in {image}')
    return {'build': build, 'fingerprint': props.get('ro.system.build.fingerprint', '')}


def require_raw(image):
    if not image.exists():
        raise SystemExit(f'missing {image}')
    if is_android_sparse(image):
        raise SystemExit(f'{image} is an Android sparse image; pc-init needs a raw one')


# ---- members ------------------------------------------------------------------------------------

def add_kernel(keys, kernel, work):
    if not kernel.exists():
        raise SystemExit(f'missing {kernel}')
    sign(keys, kernel, work / 'kernel')
    return {'name': 'kernel', 'role': 'kernel', **describe(work / 'kernel')}


def add_initrd(work):
    scratch = work / 'initrd-work'
    scratch.mkdir()
    build_initrd(work / 'initrd.img', scratch)
    shutil.rmtree(scratch)
    return {'name': 'initrd.img', 'role': 'initrd', **describe(work / 'initrd.img')}


# The loaders the ESP gets (installd/src/bootfiles.c, BOOT_BUNDLE_FILES): a ustar of exactly these four files.
BOOTLOADER_FILES = ('shimx64.efi', 'mmx64.efi', 'grubx64.efi', ENROLL_NAME)


def add_bootloader(keys, work):
    """bootloader.tar: shim, MokManager, a freshly signed GRUB (with the menu's fonts) and the builder's key.
    Installers up to 20261208-0310 refuse a package with this member (docs/UPDATES.md)."""
    shim = require_shim(os.environ, TOP)
    staged = work / 'bootloader'
    staged.mkdir()
    shutil.copy(shim['shim'], staged / BOOTLOADER_FILES[0])
    shutil.copy(shim['mokmanager'], staged / BOOTLOADER_FILES[1])
    shutil.copy(keys['der'], staged / BOOTLOADER_FILES[3])
    build_install_grub(keys, shim['shim'], staged / BOOTLOADER_FILES[2], work)
    with tarfile.open(work / 'bootloader.tar', 'w', format=tarfile.USTAR_FORMAT) as tar:
        for name in BOOTLOADER_FILES:
            info = tar.gettarinfo(str(staged / name), arcname=name)
            info.uid = info.gid = 0
            info.uname = info.gname = ''
            info.mode = 0o644
            with open(staged / name, 'rb') as f:
                tar.addfile(info, f)
    shutil.rmtree(staged)
    return {'name': 'bootloader.tar', 'role': 'bootloader', **describe(work / 'bootloader.tar')}


def require_installable_size(image):
    size = image.stat().st_size
    if size % INSTALLER_BUFFER:
        return
    raise SystemExit(f'{image} is {size} bytes, an exact multiple of {INSTALLER_BUFFER >> 10} KiB: the installed '
                     f'systems would refuse the package. Grow the image by one block first '
                     f'(truncate -s +{FS_BLOCK >> 10}K IMG && resize2fs IMG) and make the ISO from it too.')


def add_compressed(image, name, role, work):
    require_installable_size(image)
    packed = work / name
    subprocess.run(['zstd', '-q', '-f', '-T0', '-10', '--long=27', '-o', str(packed), str(image)], check=True)
    image_info = describe(image)
    return {'name': name, 'role': role, **describe(packed),
            'image_size': image_info['size'], 'image_sha256': image_info['sha256']}


def stage_files(paths, stage):
    for rel in paths:
        src = PRODUCT / rel
        if not src.exists():
            raise SystemExit(f'missing {src}')
        dest = stage / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        if src.is_dir():
            shutil.copytree(src, dest, symlinks=True, dirs_exist_ok=True)
        else:
            shutil.copy2(src, dest, follow_symlinks=False)


def tree_bytes(root):
    return sum(p.stat().st_size for p in root.rglob('*') if p.is_file() and not p.is_symlink())


# A file the base image lacks gets the label /system's files have.
DEFAULT_LABEL = 'u:object_r:system_file:s0'
LABEL_LINE = re.compile(r'^security\.selinux \(\d+\) = "([^"\\]*)')


def read_labels(image, entries):
    """Each entry's SELinux label in image (None when it is not there), with one debugfs run."""
    commands = ''.join(f'ea_get "{entry}" security.selinux\n' for entry in entries)
    out = subprocess.run(['debugfs', '-f', '-', str(image)], input=commands, capture_output=True, text=True).stdout
    labels, current = {}, None
    for line in out.splitlines():
        if line.startswith('debugfs: ea_get '):
            current = line.split('"')[1]
            labels[current] = None
        elif current and (match := LABEL_LINE.match(line)):
            labels[current] = match.group(1)
    return labels


# A file the base image lacks belongs to root and keeps the mode it was built with.
STAT_COMMAND = 'debugfs: stat '
STAT_MODE = re.compile(r'Type: (\w+).*?Mode:\s+(\d+)')
STAT_OWNER = re.compile(r'User:\s+(\d+)\s+Group:\s+(\d+)')
TYPE_BITS = {'regular': 0o100000, 'directory': 0o040000, 'symlink': 0o120000, 'character': 0o020000}


def read_stats(image, entries):
    """Each entry's {'uid', 'gid', 'mode'} in image (empty when it is not there), with one debugfs run."""
    commands = ''.join(f'stat "{entry}"\n' for entry in entries)
    out = subprocess.run(['debugfs', '-f', '-', str(image)], input=commands, capture_output=True, text=True).stdout
    stats, current = {}, None
    for line in out.splitlines():
        if line.startswith(STAT_COMMAND):
            current = line.split('"')[1]
            stats[current] = {}
        elif current and (mode := STAT_MODE.search(line)):
            stats[current]['mode'] = oct(TYPE_BITS[mode.group(1)] | int(mode.group(2), 8)).replace('0o', '0')
        elif current and (owner := STAT_OWNER.search(line)):
            stats[current].update(uid=owner.group(1), gid=owner.group(2))
    return stats


def own_overlay(image, stage, base):
    """Gives every file and folder of the overlay the owner and mode it has in the base system: mke2fs -d
    copies those of the files on the build machine, which belong to the builder."""
    entries = ['/'] + [f'/{path.relative_to(stage)}' for path in sorted(stage.rglob('*'))]
    stats = read_stats(base, entries)
    commands = ''.join(f'set_inode_field "{entry}" {field} {value}\n' for entry in entries
                       for field, value in {'uid': 0, 'gid': 0, **stats.get(entry, {})}.items())
    subprocess.run(['debugfs', '-w', '-f', '-', str(image)], input=commands, capture_output=True, text=True,
                   check=True)


# The build's file_contexts, in the order they apply: the build sorts each file from the least to the most specific
# entry, and the vendor's come last, so the last entry that names a path is the one the build gave it.
BUILD_FILE_CONTEXTS = [
    'system/etc/selinux/plat_file_contexts',
    'system/system_ext/etc/selinux/system_ext_file_contexts',
    'system/product/etc/selinux/product_file_contexts',
    'system/vendor/etc/selinux/vendor_file_contexts',
]
FILE_CONTEXT_TYPES = {'--': False, '-d': True}


def read_build_file_contexts():
    """(regex, is_dir or None, label) of every entry of the build's file_contexts under out/."""
    entries = []
    for rel in BUILD_FILE_CONTEXTS:
        path = PRODUCT / rel
        if not path.exists():
            continue
        for line in path.read_text().splitlines():
            parts = line.split()
            if len(parts) < 2 or parts[0].startswith('#'):
                continue
            kind = FILE_CONTEXT_TYPES.get(parts[1]) if len(parts) == 3 else None
            try:
                entries.append((re.compile(parts[0]), kind, parts[-1]))
            except re.error:
                continue
    return entries


def find_build_label(contexts, entry, is_dir):
    """The label the build's file_contexts give entry, or None when no entry names it."""
    found = None
    for regex, kind, label in contexts:
        if (kind is None or kind == is_dir) and regex.fullmatch(entry):
            found = label
    return found


def find_label(labels, entry, build_label=None):
    """A file the base does not have (a patch adding one) takes the label the build's file_contexts give it (a new
    service's executable, pc-wifi-p2p0.sh in #789: with its folder's vendor_file, init would not start it, in
    permissive mode too), else the label of its closest folder in the base: a new file in vendor/etc/permissions is
    vendor_configs_file like its neighbours, not system_file."""
    if labels.get(entry):
        return labels[entry]
    if build_label:
        return build_label
    for path in (str(parent) for parent in Path(entry).parents):
        if labels.get(path):
            return labels[path]
    return DEFAULT_LABEL


def label_overlay(image, stage, base):
    """Gives every file and folder of the overlay the label it has in the base system, as the build would.
    Without labels a patch's files read as unlabeled, which only works while SELinux is permissive."""
    paths = {f'/{path.relative_to(stage)}': path for path in sorted(stage.rglob('*'))}
    entries = ['/', *paths]
    labels = read_labels(base, entries)
    contexts = read_build_file_contexts()
    build_labels = {entry: find_build_label(contexts, entry, paths[entry].is_dir())
                    for entry in paths if not labels.get(entry)}
    commands = ''.join(f'ea_set "{entry}" security.selinux "{find_label(labels, entry, build_labels.get(entry))}"\n'
                       for entry in entries)
    subprocess.run(['debugfs', '-w', '-f', '-', str(image)], input=commands, capture_output=True, text=True,
                   check=True)


def grow_past_installer_buffer(image):
    """mke2fs picks the final size (a small file system gets 1 KiB blocks): checked after it."""
    size = image.stat().st_size
    if size % INSTALLER_BUFFER:
        return
    os.truncate(image, size + FS_BLOCK)
    subprocess.run(['resize2fs', str(image)], capture_output=True, check=True)


def require_in_base(base, removed):
    stats = read_stats(base, [f'/{rel}' for rel in removed])
    missing = [rel for rel in removed if not stats.get(f'/{rel}')]
    if missing:
        raise SystemExit(f'not in {base}: {", ".join(missing)}')


def whiteout_overlay(image, removed):
    """overlayfs whiteouts: a character device 0/0 in the overlay hides the base's file or folder."""
    # debugfs's mknod takes a name in the current folder, not a path.
    commands = ''.join(f'cd "/{Path(rel).parent}"\nmknod "{Path(rel).name}" c 0 0\n' for rel in removed)
    subprocess.run(['debugfs', '-w', '-f', '-', str(image)], input=commands, capture_output=True, text=True,
                   check=True)
    stats = read_stats(image, [f'/{rel}' for rel in removed])
    missing = [rel for rel in removed if not stats.get(f'/{rel}', {}).get('mode', '').startswith('020')]
    if missing:
        raise SystemExit(f'no whiteout written for {", ".join(missing)}')


def add_overlay(paths, base, work, removed=()):
    """The files as an ext4 image whose root mirrors the Android root (system/...), labeled like base,
    with a whiteout for each path removed. The folders that hold a whiteout are staged, so they get the
    base's owner, mode and label like the others."""
    require_in_base(base, removed)
    stage = work / 'overlay'
    stage.mkdir()
    stage_files(paths, stage)
    for rel in removed:
        (stage / rel).parent.mkdir(parents=True, exist_ok=True)
    image = work / 'overlay.img'
    # ext4 metadata (inode tables, block bitmaps) grows with the content: a tenth more, plus some room.
    size_kib = (tree_bytes(stage) * 11 // 10 + OVERLAY_SLACK) >> 10
    subprocess.run(['mke2fs', '-q', '-t', 'ext4', '-O', '^has_journal', '-L', 'pc-patch', '-d', str(stage),
                    str(image), f'{size_kib}K'], check=True)
    grow_past_installer_buffer(image)
    own_overlay(image, stage, base)
    label_overlay(image, stage, base)
    whiteout_overlay(image, removed)
    shutil.rmtree(stage)
    return add_compressed(image, 'overlay.img.zst', 'overlay', work)


# ---- the package --------------------------------------------------------------------------------

def sign_manifest(manifest_bytes, work, key):
    (work / 'manifest.json').write_bytes(manifest_bytes)
    subprocess.run(['openssl', 'dgst', '-sha256', '-sign', str(key), '-out', str(work / 'manifest.sig'),
                    str(work / 'manifest.json')], check=True)


def write_package(out, manifest, work, key):
    manifest_bytes = (json.dumps(manifest, indent=2) + '\n').encode()
    sign_manifest(manifest_bytes, work, key)
    tmp = out.with_name(out.name + '.tmp')
    with tarfile.open(tmp, 'w', format=tarfile.USTAR_FORMAT) as tar:
        for name in ['manifest.json', 'manifest.sig'] + [f['name'] for f in manifest['files']]:
            info = tar.gettarinfo(str(work / name), arcname=name)
            info.uid = info.gid = 0
            info.uname = info.gname = ''
            info.mode = 0o644
            with open(work / name, 'rb') as f:
                tar.addfile(info, f)
    tmp.rename(out)
    print(f'{out}: {manifest["type"]} {manifest["version"]}, {out.stat().st_size >> 20} MiB')


def build_update(a, keys, work):
    require_raw(a.system)
    files = [add_kernel(keys, a.kernel, work), add_initrd(work),
             add_compressed(a.system, 'system.img.zst', 'system', work),
             *([add_bootloader(keys, work)] if a.bootloader else [])]
    return {'format': FORMAT, 'type': 'update', 'version': a.version, 'name': '', 'description': '',
            'flavor': a.flavor, **read_build(a.system), 'files': files}


def build_patch(a, keys, work):
    require_raw(a.base)
    paths = list(a.file) + ([MODULES] if a.kernel else [])
    files = ([add_overlay(paths, a.base, work, a.remove)] if paths or a.remove else []) + \
        ([add_kernel(keys, a.kernel, work)] if a.kernel else []) + \
        ([add_initrd(work)] if a.initrd else []) + ([add_bootloader(keys, work)] if a.bootloader else [])
    if not files:
        raise SystemExit('a patch needs --file, --remove, --kernel, --initrd or --bootloader')
    return {'format': FORMAT, 'type': 'patch', 'version': a.version, 'name': a.name,
            'description': a.description, 'flavor': '', **read_build(a.base), 'files': files}


BUILDERS = {'update': build_update, 'patch': build_patch}


# ---- developer mode -----------------------------------------------------------------------------

DEVELOPER_KEY = 'developer.key'
DEVELOPER_PUBLIC = 'developer.pub.pem'
DEVELOPER_BITS = 3072


def read_fingerprint(public_pem):
    """sha256 of the DER public key: what System updates shows on the Developer mode card."""
    der = subprocess.run(['openssl', 'pkey', '-pubin', '-in', str(public_pem), '-outform', 'DER'],
                         check=True, capture_output=True).stdout
    return hashlib.sha256(der).hexdigest()


def make_developer_keys(directory):
    """A new RSA key pair; the private key is created 0600 inside a 0700 folder and never overwritten."""
    private, public = directory / DEVELOPER_KEY, directory / DEVELOPER_PUBLIC
    if private.exists():
        raise SystemExit(f'{private} already exists; keep using it, or delete it first')
    directory.mkdir(mode=0o700, parents=True, exist_ok=True)
    old_umask = os.umask(0o077)
    try:
        subprocess.run(['openssl', 'genpkey', '-algorithm', 'RSA', '-pkeyopt', f'rsa_keygen_bits:{DEVELOPER_BITS}',
                        '-out', str(private)], check=True)
        subprocess.run(['openssl', 'pkey', '-in', str(private), '-pubout', '-out', str(public)], check=True)
    finally:
        os.umask(old_umask)
    public.chmod(0o644)
    print(f'{private}: private key, keep it here and never share it')
    print(f'{public}: give this file to System updates > Developer mode')
    print(f'fingerprint: {read_fingerprint(public)}')


def is_keys_needed(a):
    """The builder's keys sign the manifest, a kernel and the loaders; a developer patch of files needs none."""
    return a.kind == 'update' or not a.sign_key or bool(a.kernel) or a.bootloader


def find_signing_key(a):
    return a.sign_key if a.kind == 'patch' and a.sign_key else find_keys_dir(os.environ, TOP) / SIGNING_KEY


BOOTLOADER_HELP = ('also carry shim, MokManager and a freshly signed GRUB for the ESP (refreshed by installers that '
                   'know the role; the ones up to 20261208-0310 refuse the package)')


def parse_args():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='kind', required=True)
    stamp = datetime.now().strftime('%Y%m%d-%H%M')
    update = sub.add_parser('update')
    update.add_argument('out', type=Path)
    update.add_argument('--system', type=Path, required=True)
    update.add_argument('--flavor', choices=['gapps', 'microg', 'none'], required=True)
    update.add_argument('--kernel', type=Path, default=TOP / 'out/kernel-pc/arch/x86/boot/bzImage')
    update.add_argument('--version', default=stamp)
    update.add_argument('--bootloader', action='store_true', help=BOOTLOADER_HELP)
    patch = sub.add_parser('patch')
    patch.add_argument('out', type=Path)
    patch.add_argument('--name', required=True)
    patch.add_argument('--description', required=True)
    patch.add_argument('--base', type=Path, required=True)
    patch.add_argument('--file', action='append', default=[])
    patch.add_argument('--remove', action='append', default=[])
    patch.add_argument('--kernel', type=Path, nargs='?', const=TOP / 'out/kernel-pc/arch/x86/boot/bzImage')
    patch.add_argument('--initrd', action='store_true')
    patch.add_argument('--version', default=stamp)
    patch.add_argument('--bootloader', action='store_true', help=BOOTLOADER_HELP)
    patch.add_argument('--sign-key', type=Path, help='sign with your developer mode key (keygen) instead of the '
                       "builder's; the patch is then accepted only while developer mode is on with its public key")
    keygen = sub.add_parser('keygen', help='make a key pair for developer mode')
    keygen.add_argument('dir', type=Path)
    a = ap.parse_args()
    if a.kind == 'patch' and a.sign_key and a.bootloader:
        raise SystemExit('--sign-key: a developer patch cannot carry the startup loaders (--bootloader)')
    if a.kind == 'patch' and a.sign_key and not a.sign_key.is_file():
        raise SystemExit(f'--sign-key: {a.sign_key} not found (make one with: make_update.py keygen DIR)')
    if a.kind == 'patch' and not all(c.isalnum() and c.islower() or c.isdigit() or c == '-' for c in a.name):
        raise SystemExit('--name: lowercase letters, digits and -')
    check_manifest_text(a)
    return a


# The text fields of manifest.json as PcInstaller's installd keeps them (installd/src/manifest.h): a char array
# each, with its terminating zero. A longer value makes parse_manifest refuse the whole package as damaged
# ("This file is damaged or is not a LineageOS update"): a 736 byte description did that to a test patch.
MANIFEST_TEXT_CAPS = {'name': 64, 'description': 400, 'version': 64}


def check_manifest_text(a):
    for field, cap in MANIFEST_TEXT_CAPS.items():
        value = getattr(a, field, None) or ''
        size = len(value.encode('utf-8'))
        if size > cap - 1:
            raise SystemExit(f'--{field}: {size} bytes, installd takes {cap - 1} at most (installd/src/manifest.h)')


def main():
    a = parse_args()
    if a.kind == 'keygen':
        return make_developer_keys(a.dir)
    keys = require_keys(os.environ, TOP) if is_keys_needed(a) else None
    a.out.parent.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='pc-package-', dir=a.out.parent))
    try:
        write_package(a.out, BUILDERS[a.kind](a, keys, work), work, find_signing_key(a))
    finally:
        shutil.rmtree(work)


if __name__ == '__main__':
    main()
