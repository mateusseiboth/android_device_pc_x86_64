/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "PcPackageBlocklist"
#include <log/log.h>

#include "PcPackageBlocklist.h"

#include <stdlib.h>

#include <android-base/file.h>
#include <android-base/strings.h>
#include <private/android_filesystem_config.h>

namespace android::pc {

namespace {

constexpr char kBlocklistPath[] = "/vendor/etc/pc_hwvideo_blocklist.txt";
// The package manager's list of installed apps: "name uid debuggable dataDir seinfo gids".
constexpr char kPackagesListPath[] = "/data/system/packages.list";

std::set<std::string> readNames() {
    std::string text;
    if (!base::ReadFileToString(kBlocklistPath, &text)) return {};
    return PcPackageBlocklist::parseNames(text);
}

}  // namespace

PcPackageBlocklist &PcPackageBlocklist::get() {
    static PcPackageBlocklist instance;
    return instance;
}

PcPackageBlocklist::PcPackageBlocklist() : mNames(readNames()) {}

std::set<std::string> PcPackageBlocklist::parseNames(const std::string &text) {
    std::set<std::string> names;
    for (const std::string &raw : base::Split(text, "\n")) {
        const std::string line = base::Trim(raw.substr(0, raw.find('#')));
        if (!line.empty()) names.insert(line);
    }
    return names;
}

bool PcPackageBlocklist::isListed(const std::string &packagesList,
                                  const std::set<std::string> &names, uid_t appId) {
    for (const std::string &line : base::Split(packagesList, "\n")) {
        const std::vector<std::string> fields = base::Split(line, " ");
        if (fields.size() < 2 || !names.contains(fields[0])) continue;
        if (strtoul(fields[1].c_str(), nullptr, 10) == appId) return true;
    }
    return false;
}

bool PcPackageBlocklist::isBlocked(uid_t uid) const {
    if (mNames.empty()) return false;
    const uid_t appId = uid % AID_USER_OFFSET;
    // System components and the platform's own uids are never apps of the list.
    if (appId < AID_APP_START) return false;
    std::string packagesList;
    if (!base::ReadFileToString(kPackagesListPath, &packagesList)) {
        ALOGW("Cannot read %s: no app is kept from the hardware decoders", kPackagesListPath);
        return false;
    }
    return isListed(packagesList, mNames, appId);
}

}  // namespace android::pc
