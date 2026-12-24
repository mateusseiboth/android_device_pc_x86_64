// Copyright (C) 2026 The LineageOS Project
// SPDX-License-Identifier: Apache-2.0

//! cros-codecs' stateless VA-API decoder behind the C interface of `pc_vadec.h`.
//!
//! cros-codecs' own Codec2 wrapper is not used: it loses the timestamp of a frame, its flush does
//! not reach the decoder and its stop can wait forever. What can fail returns an error here: Android
//! builds Rust with panic=abort, so a panic ends the process and every stream it plays.

use std::borrow::Borrow;
use std::collections::HashMap;
use std::ffi::{c_char, c_void, CStr, OsStr};
use std::fs::File;
use std::io::Cursor;
use std::os::fd::{BorrowedFd, RawFd};
use std::os::unix::ffi::OsStrExt;
use std::path::PathBuf;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};

use cros_codecs::codec::av1::parser::{
    BitDepth as Av1BitDepth, ObuAction, ParsedObu, Parser as Av1Parser, Profile as Av1Profile,
};
use cros_codecs::codec::h264::parser::{Nalu as H264Nalu, Parser as H264Parser};
use cros_codecs::codec::h265::parser::{Nalu as H265Nalu, Parser as H265Parser};
use cros_codecs::decoder::stateless::{
    av1::Av1, h264::H264, h265::H265, vp8::Vp8, vp9::Vp9, DecodeError, DynStatelessVideoDecoder,
    StatelessDecoder, StatelessVideoDecoder,
};
use cros_codecs::decoder::{BlockingMode, DecodedHandle, DecoderEvent, DynDecodedHandle};
use cros_codecs::libva::{
    BufferType, Config, Context, Display, GenericValue, Picture, ProcColorProperties,
    ProcPipelineParameterBuffer, Surface, VAConfigAttrib, VAConfigAttribType, VAEntrypoint,
    VAProfile, VASurfaceAttribType, VA_ATTRIB_NOT_SUPPORTED, VA_INVALID_SURFACE,
    VA_RT_FORMAT_YUV420, VA_RT_FORMAT_YUV420_10, VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME,
    VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
};
use cros_codecs::video_frame::generic_dma_video_frame::{DmaImportMode, GenericDmaVideoFrame};
use cros_codecs::video_frame::{ReadMapping, SurfaceKey, VideoFrame, WriteMapping};
use cros_codecs::{DecodedFormat, Fourcc, FrameLayout, PlaneLayout, Resolution};

const OK: i32 = 0;
const AGAIN: i32 = 1;
const ERROR: i32 = 2;

const CODEC_H264: i32 = 0;
const CODEC_HEVC: i32 = 1;
const CODEC_VP8: i32 = 2;
const CODEC_VP9: i32 = 3;
const CODEC_AV1: i32 = 4;

const NO_EVENT: i32 = 0;
const FRAME: i32 = 1;
const FORMAT: i32 = 2;

/// `struct pc_vadec_buffer`.
#[repr(C)]
pub struct Buffer {
    fd: RawFd,
    modifier: u64,
    width: u32,
    height: u32,
    offset: [u32; 2],
    stride: [u32; 2],
    /// DRM fourcc of the frame; 0 is NV12.
    fourcc: u32,
    id: u64,
    /// The frame is decoded into the `decode_*` buffer (same size and format) and copied into this
    /// one (`Copier`).
    has_decode_buffer: bool,
    decode_fd: RawFd,
    decode_modifier: u64,
    decode_offset: [u32; 2],
    decode_stride: [u32; 2],
}

const DRM_FORMAT_NV12: u32 = 0x3231_564e;
const DRM_FORMAT_P010: u32 = 0x3031_3050;

/// `struct pc_vadec_event`.
#[repr(C)]
pub struct Event {
    kind: i32,
    id: u64,
    timestamp: u64,
    display_width: u32,
    display_height: u32,
    coded_width: u32,
    coded_height: u32,
    min_frames: u32,
    /// 8, or 10 for the P010 frames of a 10-bit stream.
    bit_depth: u32,
}

/// `struct pc_vadec_caps`.
#[repr(C)]
#[derive(Default)]
pub struct Caps {
    is_supported: bool,
    is_main10: bool,
    min_width: u32,
    min_height: u32,
    max_width: u32,
    max_height: u32,
}

/// `struct pc_vadec_debug_frame`.
#[repr(C)]
pub struct DebugFrame {
    surface: u32,
    data: *const u8,
    size: usize,
}

/// `struct pc_vadec_callbacks`.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Callbacks {
    ctx: *mut c_void,
    alloc: unsafe extern "C" fn(*mut c_void, *mut Buffer) -> bool,
    release: unsafe extern "C" fn(*mut c_void, u64),
}

/// Sends the bridge's messages, and cros-codecs', to logcat under `pc_vadec`. The `log` crate drops
/// every message until a logger is set, and nothing else in the service sets one: why a stream
/// failed (#450) never reached the log. Called at each entry that starts work; only the first sets it.
fn init_logging() {
    android_logger::init_once(
        android_logger::Config::default()
            .with_tag("pc_vadec")
            .with_max_level(log::LevelFilter::Info),
    );
}

/// The ids of the buffers the decoder has dropped, told to the caller at the end of each call: a
/// frame can be dropped deep inside the decoder, where calling out is not safe.
type Dropped = Arc<Mutex<Vec<u64>>>;

/// The caller's buffer while the decoder, or the caller through an event, holds it.
#[derive(Debug)]
struct Frame {
    /// What the decoder writes: the caller's buffer, or the one the caller gave to decode into.
    inner: GenericDmaVideoFrame,
    /// The caller's buffer when `inner` is the one to decode into: the picture is copied here.
    output: Option<GenericDmaVideoFrame>,
    /// The picture is in `output` already: VP9 and AV1 show a frame again, it is copied once.
    is_copied: AtomicBool,
    id: u64,
    dropped: Dropped,
}

impl VideoFrame for Frame {
    type MemDescriptor = <GenericDmaVideoFrame as VideoFrame>::MemDescriptor;
    type NativeHandle = <GenericDmaVideoFrame as VideoFrame>::NativeHandle;

    fn fourcc(&self) -> Fourcc {
        self.inner.fourcc()
    }

    fn resolution(&self) -> Resolution {
        self.inner.resolution()
    }

    fn get_plane_size(&self) -> Vec<usize> {
        self.inner.get_plane_size()
    }

    fn get_plane_pitch(&self) -> Vec<usize> {
        self.inner.get_plane_pitch()
    }

    fn map<'a>(&'a self) -> Result<Box<dyn ReadMapping<'a> + 'a>, String> {
        self.inner.map()
    }

    fn map_mut<'a>(&'a mut self) -> Result<Box<dyn WriteMapping<'a> + 'a>, String> {
        self.inner.map_mut()
    }

    fn to_native_handle(&self, display: &Rc<Display>) -> Result<Self::NativeHandle, String> {
        self.inner.to_native_handle(display)
    }

    /// The dmabuf's: every frame imported from one buffer of the caller decodes into one surface.
    fn surface_key(&self) -> Option<SurfaceKey> {
        self.inner.surface_key()
    }
}

impl Drop for Frame {
    fn drop(&mut self) {
        if let Ok(mut dropped) = self.dropped.lock() {
            dropped.push(self.id);
        }
    }
}

/// One dmabuf and where the two planes of an NV12 or P010 frame are in it.
struct Planes {
    fd: RawFd,
    modifier: u64,
    offset: [u32; 2],
    stride: [u32; 2],
}

fn read_fourcc(buffer: &Buffer) -> Option<u32> {
    match buffer.fourcc {
        0 | DRM_FORMAT_NV12 => Some(DRM_FORMAT_NV12),
        DRM_FORMAT_P010 => Some(DRM_FORMAT_P010),
        other => {
            log::error!("buffer {} has the format 0x{other:08x}, which is not decoded into", buffer.id);
            None
        }
    }
}

fn import_planes(
    buffer: &Buffer,
    fourcc: u32,
    planes: &Planes,
    mode: DmaImportMode,
) -> Option<GenericDmaVideoFrame> {
    if planes.fd < 0 {
        return None;
    }
    // SAFETY: the caller keeps the descriptor open for the length of the callback that gave it.
    let fd = unsafe { BorrowedFd::borrow_raw(planes.fd) }.try_clone_to_owned().ok()?;
    let plane = |n: usize| PlaneLayout {
        buffer_index: 0,
        offset: planes.offset[n] as usize,
        stride: planes.stride[n] as usize,
    };
    let layout = FrameLayout {
        format: (Fourcc::from(fourcc), planes.modifier),
        size: Resolution { width: buffer.width, height: buffer.height },
        planes: vec![plane(0), plane(1)],
    };
    match GenericDmaVideoFrame::new(vec![File::from(fd)], layout) {
        Ok(frame) => Some(frame.with_import_mode(mode)),
        Err(e) => {
            log::error!("buffer {} cannot be used: {e}", buffer.id);
            None
        }
    }
}

fn import(buffer: &Buffer, dropped: &Dropped, mode: DmaImportMode) -> Option<Frame> {
    let fourcc = read_fourcc(buffer)?;
    let output = Planes {
        fd: buffer.fd,
        modifier: buffer.modifier,
        offset: buffer.offset,
        stride: buffer.stride,
    };
    let output = import_planes(buffer, fourcc, &output, mode)?;
    let (inner, output) = match buffer.has_decode_buffer {
        false => (output, None),
        true => {
            let decode = Planes {
                fd: buffer.decode_fd,
                modifier: buffer.decode_modifier,
                offset: buffer.decode_offset,
                stride: buffer.decode_stride,
            };
            (import_planes(buffer, fourcc, &decode, mode)?, Some(output))
        }
    };
    Some(Frame {
        inner,
        output,
        is_copied: AtomicBool::new(false),
        id: buffer.id,
        dropped: dropped.clone(),
    })
}

/// A VA surface of the caller's linear buffer, destroyed only once the hardware is done with it.
struct TargetSurface(Surface<GenericDmaVideoFrame>);

impl Drop for TargetSurface {
    fn drop(&mut self) {
        // vaDestroySurfaces follows, in the drop of the surface.
        if let Err(e) = self.0.sync() {
            log::debug!("surface {} destroyed after a failed sync: {e}", self.0.id());
        }
    }
}

/// What a picture of the video processor holds as its target.
#[derive(Clone)]
struct SharedTarget(Rc<TargetSurface>);

impl Borrow<Surface<GenericDmaVideoFrame>> for SharedTarget {
    fn borrow(&self) -> &Surface<GenericDmaVideoFrame> {
        &self.0 .0
    }
}

struct CachedTarget {
    surface: SharedTarget,
    /// The number of the last copy into it.
    last_copy: u64,
}

/// A buffer of the caller's that got no copy in this many is taken as gone from its pool.
const STALE_AFTER_COPIES: u64 = 64;

/// Copies a picture from the buffer it was decoded into to the caller's linear buffer
/// (`Frame::output`), with the GPU's video processor. Intel's media drivers (iHD, and i965 for the
/// GPUs before Broadwell) write a decoded frame tiled whatever the layout of the buffer they are
/// given (#62): the caller gives them a tiled buffer to decode into, and the video processor, which
/// does write the layout of its target, puts the frame into the linear one an app reads (#125).
///
/// As the decoder does for the surfaces it decodes into (#472), the VA surface of each of the
/// caller's buffers is made once and kept, keyed by the dmabuf and its layout, not made and
/// destroyed for every picture: that churn kept iHD recycling its render target table.
struct Copier {
    /// Before `context`: the surfaces go first.
    targets: HashMap<SurfaceKey, CachedTarget>,
    /// Copies done since the decoder started.
    copies: u64,
    /// The video processor's context, and the size it was opened for.
    context: Option<(Rc<Context>, Resolution)>,
    display: Rc<Display>,
    /// The driver writes its frames tiled whatever the buffer says.
    is_tiled_writer: bool,
}

impl Copier {
    fn new(display: Rc<Display>) -> Self {
        let vendor = display.query_vendor_string().unwrap_or_default();
        let is_tiled_writer = vendor.starts_with("Intel");
        if is_tiled_writer {
            log::info!("{vendor}: linear buffers get their frames through the video processor");
        }
        Self { targets: HashMap::new(), copies: 0, context: None, display, is_tiled_writer }
    }

    fn open_context(&mut self, size: Resolution) -> Result<Rc<Context>, String> {
        if let Some((context, opened)) = &self.context {
            if *opened == size {
                return Ok(context.clone());
            }
        }
        // A new size is a new sequence: the buffers of the old one are not given again. Every copy
        // is waited for before it returns, so no target is still written.
        self.targets.clear();
        let config = self
            .display
            .create_config(vec![], VAProfile::VAProfileNone, VAEntrypoint::VAEntrypointVideoProc)
            .map_err(|e| format!("no video processor: {e}"))?;
        let context = self
            .display
            .create_context::<()>(&config, size.width, size.height, None, true)
            .map_err(|e| format!("no video processor context: {e}"))?;
        self.context = Some((context.clone(), size));
        Ok(context)
    }

    /// The surface of the caller's buffer `output`: the one made for its memory before, or a new one.
    fn read_target(&mut self, output: &GenericDmaVideoFrame) -> Result<SharedTarget, String> {
        let Some(key) = output.surface_key() else { return self.import_target(output) };
        if let Some(cached) = self.targets.get_mut(&key) {
            cached.last_copy = self.copies;
            return Ok(cached.surface.clone());
        }
        let surface = self.import_target(output)?;
        let copies = self.copies;
        self.targets.retain(|_, cached| copies - cached.last_copy <= STALE_AFTER_COPIES);
        self.targets.insert(key, CachedTarget { surface: surface.clone(), last_copy: copies });
        Ok(surface)
    }

    fn import_target(&self, output: &GenericDmaVideoFrame) -> Result<SharedTarget, String> {
        let surface = output.to_native_handle(&self.display)?;
        Ok(SharedTarget(Rc::new(TargetSurface(surface))))
    }

    /// Puts the picture of `frame`, decoded into the surface `source`, into the caller's buffer,
    /// once. Nothing to do for a frame decoded straight into it. Whole surfaces of one size and
    /// format: no scaling, no color conversion. `source` stays the decoder's, which keeps it until
    /// the picture is given back, so it is not destroyed meanwhile.
    fn copy(&mut self, frame: &Frame, source: u32) -> Result<(), String> {
        let Some(output) = &frame.output else { return Ok(()) };
        if frame.is_copied.load(Ordering::Relaxed) {
            return Ok(());
        }
        self.copies += 1;
        let context = self.open_context(frame.inner.resolution())?;
        let target = self.read_target(output)?;
        let params = ProcPipelineParameterBuffer::new(
            source,
            None,
            0,
            None,
            0,
            0,
            0,
            0,
            None,
            None,
            None,
            0,
            None,
            0,
            None,
            0,
            0,
            ProcColorProperties::default(),
            ProcColorProperties::default(),
            0,
            None,
        );
        let params = context
            .create_buffer(BufferType::ProcPipelineParameter(params))
            .map_err(|e| e.to_string())?;
        let mut picture = Picture::new(0, context, target);
        picture.add_buffer(params);
        let picture = picture
            .begin()
            .and_then(|picture| picture.render())
            .and_then(|picture| picture.end())
            .map_err(|e| e.to_string())?;
        // The copy is done before the target goes back to the caller, and before any surface goes.
        picture.sync().map_err(|(e, _)| e.to_string())?;
        frame.is_copied.store(true, Ordering::Relaxed);
        Ok(())
    }
}

type Decoder = DynStatelessVideoDecoder<Frame>;

/// The decoder of `codec` on `node`, how the driver takes the caller's dmabufs, and its display.
fn open_decoder(node: &CStr, codec: i32) -> Option<(Decoder, DmaImportMode, Rc<Display>)> {
    let path = PathBuf::from(OsStr::from_bytes(node.to_bytes()));
    let display = Display::open_drm_display(path).ok()?;
    let mode = read_import_mode(&display, base_profile(codec)?)?;
    let shared = display.clone();
    let blocking = BlockingMode::NonBlocking;
    let decoder: Decoder = match codec {
        CODEC_H264 => {
            StatelessDecoder::<H264, _>::new_vaapi(display, blocking).ok()?.into_trait_object()
        }
        CODEC_HEVC => {
            StatelessDecoder::<H265, _>::new_vaapi(display, blocking).ok()?.into_trait_object()
        }
        CODEC_VP8 => StatelessDecoder::<Vp8, _>::new_vaapi(display, blocking).ok()?.into_trait_object(),
        CODEC_VP9 => StatelessDecoder::<Vp9, _>::new_vaapi(display, blocking).ok()?.into_trait_object(),
        CODEC_AV1 => StatelessDecoder::<Av1, _>::new_vaapi(display, blocking).ok()?.into_trait_object(),
        _ => return None,
    };
    Some((decoder, mode, shared))
}

/// The profile each codec cannot do without: 8-bit 4:2:0, the only one the bridge decodes.
fn base_profile(codec: i32) -> Option<i32> {
    match codec {
        CODEC_H264 => Some(VAProfile::VAProfileH264Main),
        CODEC_HEVC => Some(VAProfile::VAProfileHEVCMain),
        CODEC_VP8 => Some(VAProfile::VAProfileVP8Version0_3),
        CODEC_VP9 => Some(VAProfile::VAProfileVP9Profile0),
        CODEC_AV1 => Some(VAProfile::VAProfileAV1Profile0),
        _ => None,
    }
}

fn read_attribute(attribute: &VAConfigAttrib) -> u32 {
    match attribute.value {
        VA_ATTRIB_NOT_SUPPORTED => 0,
        value => value,
    }
}

/// The driver's decoder for `profile` (VLD) that writes `rt_format` (8-bit 4:2:0 or 10-bit 4:2:0),
/// with the largest picture it says it takes (0 when it does not say).
fn read_decoder(display: &Display, profile: i32, rt_format: u32) -> Option<(u32, u32)> {
    let entrypoints = display.query_config_entrypoints(profile).ok()?;
    if !entrypoints.contains(&VAEntrypoint::VAEntrypointVLD) {
        return None;
    }
    let mut attributes = [
        VAConfigAttrib { type_: VAConfigAttribType::VAConfigAttribRTFormat, value: 0 },
        VAConfigAttrib { type_: VAConfigAttribType::VAConfigAttribMaxPictureWidth, value: 0 },
        VAConfigAttrib { type_: VAConfigAttribType::VAConfigAttribMaxPictureHeight, value: 0 },
    ];
    display.get_config_attributes(profile, VAEntrypoint::VAEntrypointVLD, &mut attributes).ok()?;
    let [format, width, height] = &attributes;
    if read_attribute(format) & rt_format == 0 {
        return None;
    }
    Some((read_attribute(width), read_attribute(height)))
}

/// One of the surface limits (`VASurfaceAttribMinWidth` and the like) of a config, 0 when the
/// driver does not give it.
fn read_surface_limit(config: &mut Config, kind: VASurfaceAttribType::Type) -> u32 {
    let Ok(values) = config.query_surface_attributes_by_type(kind) else { return 0 };
    let integer = |value: &GenericValue| match value {
        GenericValue::Integer(n) => u32::try_from(*n).ok(),
        _ => None,
    };
    values.iter().find_map(integer).unwrap_or(0)
}

/// How the driver takes the caller's dmabufs: `VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2` when it lists
/// it (Mesa, iHD), else the older `VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME` (i965, the VA driver for
/// Intel GPUs before Broadwell). A driver with neither would read the descriptor as another
/// structure, so it is not used for decoding (None). A driver that does not answer is given the
/// benefit of the doubt, with DRM_PRIME_2.
fn read_import_mode(display: &Rc<Display>, profile: i32) -> Option<DmaImportMode> {
    let attributes = vec![VAConfigAttrib {
        type_: VAConfigAttribType::VAConfigAttribRTFormat,
        value: VA_RT_FORMAT_YUV420,
    }];
    let Ok(mut config) = display.create_config(attributes, profile, VAEntrypoint::VAEntrypointVLD)
    else {
        return Some(DmaImportMode::DrmPrime2);
    };
    let Ok(values) =
        config.query_surface_attributes_by_type(VASurfaceAttribType::VASurfaceAttribMemoryType)
    else {
        return Some(DmaImportMode::DrmPrime2);
    };
    let is_listed = |memory_type: u32| {
        values.iter().any(|value| match value {
            GenericValue::Integer(n) => (*n as u32) & memory_type != 0,
            _ => false,
        })
    };
    if values.is_empty() || is_listed(VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2) {
        return Some(DmaImportMode::DrmPrime2);
    }
    is_listed(VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME).then_some(DmaImportMode::DrmPrime)
}

/// What the driver says about the size of the pictures it takes: (min width, min height, max width,
/// max height), 0 where it says nothing. `max` is what `vaGetConfigAttributes` gave, used when the
/// surface attributes do not have it.
fn read_size_limits(display: &Rc<Display>, profile: i32, max: (u32, u32)) -> (u32, u32, u32, u32) {
    let attributes = vec![VAConfigAttrib {
        type_: VAConfigAttribType::VAConfigAttribRTFormat,
        value: VA_RT_FORMAT_YUV420,
    }];
    let Ok(mut config) = display.create_config(attributes, profile, VAEntrypoint::VAEntrypointVLD)
    else {
        return (0, 0, max.0, max.1);
    };
    let min_width = read_surface_limit(&mut config, VASurfaceAttribType::VASurfaceAttribMinWidth);
    let min_height = read_surface_limit(&mut config, VASurfaceAttribType::VASurfaceAttribMinHeight);
    let max_width = read_surface_limit(&mut config, VASurfaceAttribType::VASurfaceAttribMaxWidth);
    let max_height = read_surface_limit(&mut config, VASurfaceAttribType::VASurfaceAttribMaxHeight);
    (min_width, min_height, max_width.max(max.0), max_height.max(max.1))
}

/// The 10-bit 4:2:0 profile a codec decodes into P010 frames, which the driver may lack while it
/// has the base one. Only HEVC Main 10 for now (VP9 profile 2 and AV1 10-bit are not decoded).
fn ten_bit_profile(codec: i32) -> Option<i32> {
    match codec {
        CODEC_HEVC => Some(VAProfile::VAProfileHEVCMain10),
        _ => None,
    }
}

/// Whether the driver of `node` decodes `codec`, and the pictures it takes. cros-codecs makes an
/// H.264 context first for every codec, so a driver without H.264 is not supported for any.
fn query_caps(node: &CStr, codec: i32) -> Caps {
    let Some(profile) = base_profile(codec) else { return Caps::default() };
    let path = PathBuf::from(OsStr::from_bytes(node.to_bytes()));
    let Ok(display) = Display::open_drm_display(path) else { return Caps::default() };
    let Some(max) = read_decoder(&display, profile, VA_RT_FORMAT_YUV420) else {
        return Caps::default();
    };
    if read_decoder(&display, VAProfile::VAProfileH264Main, VA_RT_FORMAT_YUV420).is_none() {
        return Caps::default();
    }
    if read_import_mode(&display, profile).is_none() {
        log::warn!("the driver imports dmabufs as neither DRM_PRIME_2 nor DRM_PRIME: not used for decoding");
        return Caps::default();
    }
    let is_main10 = ten_bit_profile(codec)
        .is_some_and(|ten_bit| read_decoder(&display, ten_bit, VA_RT_FORMAT_YUV420_10).is_some());
    let (min_width, min_height, max_width, max_height) = read_size_limits(&display, profile, max);
    Caps { is_supported: true, is_main10, min_width, min_height, max_width, max_height }
}

/// VP8, VP9 and AV1 show a frame as soon as its data is decoded, in the order the data came.
fn is_shown_in_order(codec: i32) -> bool {
    matches!(codec, CODEC_VP8 | CODEC_VP9 | CODEC_AV1)
}

/// VP8 and VP9 take one frame (or superframe) per buffer, whatever its length says.
fn is_one_unit_per_buffer(codec: i32) -> bool {
    matches!(codec, CODEC_VP8 | CODEC_VP9)
}

// Streams the bridge does not decode. cros-codecs writes NV12 for 8-bit 4:2:0 and P010 for HEVC
// Main 10; any other 10-bit stream would come out as a wrong picture, and some inputs make it panic
// (an HEVC profile it has no case for, an AV1 OBU without a size or longer than its data), which
// ends the process. So what is not known to be fine is refused here, before the decoder sees it,
// as an error of the stream.

/// The byte after the first `00 00 01` start code of `data`.
fn find_nal_header(data: &[u8]) -> Option<u8> {
    let at = data.windows(3).position(|window| window == [0, 0, 1])?;
    data.get(at + 3).copied()
}

fn check_h264(data: &[u8]) -> Result<(), &'static str> {
    const SPS: u8 = 7;
    if find_nal_header(data).map(|header| header & 0x1f) != Some(SPS) {
        return Ok(());
    }
    let Ok(nalu) = H264Nalu::next(&mut Cursor::new(data)) else { return Ok(()) };
    let mut parser = H264Parser::default();
    // What cannot be parsed is the decoder's to refuse.
    let Ok(sps) = parser.parse_sps(&nalu) else { return Ok(()) };
    let is_8bit_420 = sps.bit_depth_luma_minus8 == 0
        && sps.bit_depth_chroma_minus8 == 0
        && sps.chroma_format_idc == 1;
    is_8bit_420.then_some(()).ok_or("H.264 that is not 8-bit 4:2:0")
}

/// `is_ten_bit`: the driver has HEVC Main 10 (`Caps::is_main10`).
fn check_h265(data: &[u8], is_ten_bit: bool) -> Result<(), &'static str> {
    const SPS: u8 = 33;
    if find_nal_header(data).map(|header| (header >> 1) & 0x3f) != Some(SPS) {
        return Ok(());
    }
    let Ok(nalu) = H265Nalu::next(&mut Cursor::new(data)) else { return Ok(()) };
    let mut parser = H265Parser::default();
    let Ok(sps) = parser.parse_sps(&nalu) else { return Ok(()) };
    // Main, Main 10 and Main Still Picture, 4:2:0, with the same depth for luma and chroma: 8 bits,
    // or 10 when the driver has Main 10 (the frames then come out as P010).
    let is_main = matches!(sps.profile_tier_level.general_profile_idc, 1..=3);
    let is_depth_ok = match (sps.bit_depth_luma_minus8, sps.bit_depth_chroma_minus8) {
        (0, 0) => true,
        (2, 2) => is_ten_bit,
        _ => false,
    };
    let is_420 = sps.chroma_format_idc == 1;
    (is_main && is_depth_ok && is_420).then_some(()).ok_or(match is_ten_bit {
        true => "HEVC that is not Main or Main 10 4:2:0",
        false => "HEVC that is not Main 8-bit 4:2:0",
    })
}

fn check_vp9(data: &[u8]) -> Result<(), &'static str> {
    // After the two bits of frame_marker come the low and the high bit of the profile.
    let Some(&first) = data.first() else { return Ok(()) };
    let profile = ((first >> 5) & 1) | (((first >> 4) & 1) << 1);
    (profile == 0).then_some(()).ok_or("VP9 that is not profile 0")
}

/// leb128() of the AV1 specification: the value and how many bytes it took.
fn read_leb128(data: &[u8]) -> Option<(usize, usize)> {
    let mut value = 0usize;
    for (n, byte) in data.iter().take(8).enumerate() {
        value |= usize::from(byte & 0x7f) << (n * 7);
        if byte & 0x80 == 0 {
            return Some((value, n + 1));
        }
    }
    None
}

/// The type and the whole length of the OBU `data` starts with, when it has a size and is all
/// there.
fn read_av1_obu(data: &[u8]) -> Option<(u8, usize)> {
    let header = *data.first()?;
    let (is_forbidden, has_extension, has_size) =
        (header & 0x80 != 0, header & 0x04 != 0, header & 0x02 != 0);
    if is_forbidden || !has_size {
        return None;
    }
    let start = 1 + usize::from(has_extension);
    let (size, size_bytes) = read_leb128(data.get(start..)?)?;
    let end = start.checked_add(size_bytes)?.checked_add(size)?;
    (end <= data.len()).then_some(((header >> 3) & 0x0f, end))
}

fn check_av1_sequence(obu: &[u8]) -> Result<(), &'static str> {
    let mut parser = Av1Parser::default();
    let Ok(ObuAction::Process(obu)) = parser.read_obu(obu) else { return Ok(()) };
    let Ok(ParsedObu::SequenceHeader(sequence)) = parser.parse_obu(obu) else { return Ok(()) };
    let is_main_8bit = matches!(sequence.seq_profile, Av1Profile::Profile0)
        && matches!(sequence.bit_depth, Av1BitDepth::Depth8)
        && !sequence.color_config.mono_chrome;
    is_main_8bit.then_some(()).ok_or("AV1 that is not profile 0 8-bit 4:2:0")
}

fn check_av1(data: &[u8]) -> Result<(), &'static str> {
    const SEQUENCE_HEADER: u8 = 1;
    let (kind, length) = read_av1_obu(data).ok_or("AV1 data that is not whole OBUs with a size")?;
    if kind != SEQUENCE_HEADER {
        return Ok(());
    }
    check_av1_sequence(data.get(..length).ok_or("AV1 OBU longer than its data")?)
}

/// What starts `data`, which is where the decoder looks (it takes one NAL unit or OBU per call).
fn check_stream(codec: i32, data: &[u8], is_ten_bit: bool) -> Result<(), &'static str> {
    match codec {
        CODEC_H264 => check_h264(data),
        CODEC_HEVC => check_h265(data, is_ten_bit),
        CODEC_VP9 => check_vp9(data),
        CODEC_AV1 => check_av1(data),
        _ => Ok(()),
    }
}

/// `struct pc_vadec`: an open decoder.
pub struct Bridge {
    /// Dropped before `held`'s frames and before the last look at `dropped`.
    decoder: Option<Decoder>,
    codec: i32,
    /// How the driver takes the dmabufs of the output frames.
    import_mode: DmaImportMode,
    /// The driver decodes the 10-bit profile of the codec (`Caps::is_main10`).
    is_ten_bit: bool,
    /// The timestamp of the last data the decoder took.
    last_timestamp: u64,
    callbacks: Callbacks,
    /// Frames given out in events, and how many of those were not put back yet: VP9 and AV1 show
    /// the same frame again.
    held: HashMap<u64, (Arc<Frame>, usize)>,
    dropped: Dropped,
    /// `pc_vadec_set_debug`: the last FRAME event of each buffer in `held` keeps its handle in
    /// `shown`, for `pc_vadec_read_debug_frame`.
    is_debug: bool,
    shown: HashMap<u64, DynDecodedHandle<Frame>>,
    /// The picture `pc_vadec_read_debug_frame` read back last.
    read_back: Vec<u8>,
    /// Puts the pictures decoded into a native buffer into the caller's linear one (#125).
    copier: Copier,
}

impl Bridge {
    /// Outside of the decoder: the release callback may do anything but call back into it.
    fn tell_dropped(&mut self) {
        let ids = match self.dropped.lock() {
            Ok(mut dropped) => std::mem::take(&mut *dropped),
            Err(_) => return,
        };
        for id in ids {
            // SAFETY: the caller promises callbacks that live as long as the decoder.
            unsafe { (self.callbacks.release)(self.callbacks.ctx, id) };
        }
    }

    fn decode(&mut self, timestamp: u64, data: &[u8]) -> Result<usize, i32> {
        let callbacks = self.callbacks;
        let dropped = self.dropped.clone();
        let import_mode = self.import_mode;
        let mut alloc = || {
            let mut buffer = Buffer {
                fd: -1,
                modifier: 0,
                width: 0,
                height: 0,
                offset: [0; 2],
                stride: [0; 2],
                fourcc: 0,
                id: 0,
                has_decode_buffer: false,
                decode_fd: -1,
                decode_modifier: 0,
                decode_offset: [0; 2],
                decode_stride: [0; 2],
            };
            // SAFETY: the caller promises callbacks that live as long as the decoder.
            let is_filled = unsafe { (callbacks.alloc)(callbacks.ctx, &mut buffer) };
            is_filled.then(|| import(&buffer, &dropped, import_mode)).flatten()
        };
        if let Err(reason) = check_stream(self.codec, data, self.is_ten_bit) {
            log::error!("decode: {reason}");
            return Err(ERROR);
        }
        let decoder = self.decoder.as_mut().ok_or(ERROR)?;
        match decoder.decode(timestamp, data, &mut alloc) {
            Ok(used) => {
                self.last_timestamp = timestamp;
                Ok(if used > 0 && is_one_unit_per_buffer(self.codec) { data.len() } else { used })
            }
            Err(DecodeError::CheckEvents | DecodeError::NotEnoughOutputBuffers(_)) => Err(AGAIN),
            Err(e) => {
                log::error!("decode: {e}");
                Err(ERROR)
            }
        }
    }

    fn next_event(&mut self, event: &mut Event) -> Result<(), i32> {
        let decoder = self.decoder.as_mut().ok_or(ERROR)?;
        match decoder.next_event() {
            None => event.kind = NO_EVENT,
            Some(DecoderEvent::FrameReady(handle)) => {
                handle.sync().map_err(|e| {
                    log::error!("frame {}: {e}", handle.timestamp());
                    ERROR
                })?;
                let frame = handle.video_frame();
                let id = frame.id;
                // The decoder's own surface of the picture, which `handle` keeps alive, is the
                // video processor's source.
                let surface = handle.native_id().ok_or(ERROR)?;
                self.copier.copy(&frame, surface).map_err(|e| {
                    log::error!("frame {}: not copied into its buffer: {e}", handle.timestamp());
                    ERROR
                })?;
                event.kind = FRAME;
                event.id = id;
                // A frame shown again (VP9, AV1) still carries the timestamp of the data that
                // first decoded it, and the caller waits for the data that shows it now.
                event.timestamp = match is_shown_in_order(self.codec) {
                    true => self.last_timestamp,
                    false => handle.timestamp(),
                };
                event.display_width = handle.display_resolution().width;
                event.display_height = handle.display_resolution().height;
                self.held.entry(id).or_insert((frame, 0)).1 += 1;
                if self.is_debug {
                    self.shown.insert(id, handle);
                }
            }
            Some(DecoderEvent::FormatChanged) => {
                let info = decoder.stream_info().ok_or(ERROR)?;
                event.kind = FORMAT;
                event.display_width = info.display_resolution.width;
                event.display_height = info.display_resolution.height;
                event.coded_width = info.coded_resolution.width;
                event.coded_height = info.coded_resolution.height;
                event.min_frames = info.min_num_frames as u32;
                event.bit_depth = match info.format {
                    DecodedFormat::P010 => 10,
                    _ => 8,
                };
            }
        }
        Ok(())
    }
}

/// Runs `body`, then tells the caller what was dropped meanwhile.
fn enter(dec: *mut Bridge, body: impl FnOnce(&mut Bridge) -> Result<(), i32>) -> i32 {
    // SAFETY: dec comes from pc_vadec_open and is used by one thread, between open and close.
    let Some(bridge) = (unsafe { dec.as_mut() }) else { return ERROR };
    let result = body(bridge);
    bridge.tell_dropped();
    result.err().unwrap_or(OK)
}

/// # Safety
/// `node` is a C string and `caps` is valid.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_query_caps(
    node: *const c_char,
    codec: i32,
    caps: *mut Caps,
) -> bool {
    init_logging();
    // SAFETY: see above.
    let Some(caps) = (unsafe { caps.as_mut() }) else { return false };
    *caps = Caps::default();
    if node.is_null() {
        return false;
    }
    // SAFETY: see above.
    *caps = query_caps(unsafe { CStr::from_ptr(node) }, codec);
    caps.is_supported
}

/// # Safety
/// `node` is a C string.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_is_supported(node: *const c_char, codec: i32) -> bool {
    let mut caps = Caps::default();
    // SAFETY: see above.
    unsafe { pc_vadec_query_caps(node, codec, &mut caps) }
}

/// # Safety
/// `node` is a C string and `callbacks` is valid; what they point at outlives the decoder.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_open(
    node: *const c_char,
    codec: i32,
    callbacks: *const Callbacks,
) -> *mut Bridge {
    init_logging();
    // SAFETY: see above.
    let (node, callbacks) = unsafe { (CStr::from_ptr(node), *callbacks) };
    let caps = query_caps(node, codec);
    match caps.is_supported.then(|| open_decoder(node, codec)).flatten() {
        Some((decoder, import_mode, display)) => Box::into_raw(Box::new(Bridge {
            decoder: Some(decoder),
            codec,
            import_mode,
            is_ten_bit: caps.is_main10,
            last_timestamp: 0,
            callbacks,
            held: HashMap::new(),
            dropped: Arc::default(),
            is_debug: false,
            shown: HashMap::new(),
            read_back: Vec::new(),
            copier: Copier::new(display),
        })),
        None => std::ptr::null_mut(),
    }
}

/// # Safety
/// `dec` is open, and this is not called from one of its callbacks.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_writes_tiled(dec: *const Bridge) -> bool {
    // SAFETY: see above.
    unsafe { dec.as_ref() }.is_some_and(|bridge| bridge.copier.is_tiled_writer)
}

/// # Safety
/// `dec` is open, `data` has `size` bytes and `used` is valid.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_decode(
    dec: *mut Bridge,
    timestamp: u64,
    data: *const u8,
    size: usize,
    used: *mut usize,
) -> i32 {
    // SAFETY: see above.
    let (data, used) = unsafe { (std::slice::from_raw_parts(data, size), &mut *used) };
    *used = 0;
    enter(dec, |bridge| bridge.decode(timestamp, data).map(|n| *used = n))
}

/// # Safety
/// `dec` is open.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_flush(dec: *mut Bridge) -> i32 {
    enter(dec, |bridge| {
        let decoder = bridge.decoder.as_mut().ok_or(ERROR)?;
        decoder.flush().map_err(|e| {
            log::error!("flush: {e}");
            ERROR
        })
    })
}

/// # Safety
/// `dec` is open and `event` is valid.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_next_event(dec: *mut Bridge, event: *mut Event) -> i32 {
    // SAFETY: see above.
    let event = unsafe { &mut *event };
    event.kind = NO_EVENT;
    enter(dec, |bridge| bridge.next_event(event))
}

/// # Safety
/// `dec` is open.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_put_frame(dec: *mut Bridge, id: u64) {
    enter(dec, |bridge| {
        let left = bridge.held.get_mut(&id).map(|(_, shown)| {
            *shown -= 1;
            *shown
        });
        if left == Some(0) {
            bridge.held.remove(&id);
            bridge.shown.remove(&id);
        }
        Ok(())
    });
}

/// # Safety
/// `dec` is open.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_set_debug(dec: *mut Bridge, is_on: bool) {
    enter(dec, |bridge| {
        bridge.is_debug = is_on;
        if !is_on {
            bridge.shown.clear();
        }
        Ok(())
    });
}

/// # Safety
/// `dec` is open and `out` is valid.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_read_debug_frame(
    dec: *mut Bridge,
    id: u64,
    out: *mut DebugFrame,
) -> bool {
    // SAFETY: see above.
    let out = unsafe { &mut *out };
    *out = DebugFrame { surface: VA_INVALID_SURFACE, data: std::ptr::null(), size: 0 };
    let status = enter(dec, |bridge| {
        let handle = bridge.shown.get(&id).ok_or(ERROR)?;
        out.surface = handle.native_id().unwrap_or(VA_INVALID_SURFACE);
        bridge.read_back = handle.read_back().unwrap_or_else(|e| {
            log::error!("frame {id} is not read back: {e:#}");
            Vec::new()
        });
        if !bridge.read_back.is_empty() {
            out.data = bridge.read_back.as_ptr();
            out.size = bridge.read_back.len();
        }
        Ok(())
    });
    status == OK
}

/// # Safety
/// `dec` is open, and not used again.
#[no_mangle]
pub unsafe extern "C" fn pc_vadec_close(dec: *mut Bridge) {
    if dec.is_null() {
        return;
    }
    // SAFETY: dec came from Box::into_raw in pc_vadec_open.
    let mut bridge = unsafe { Box::from_raw(dec) };
    drop(bridge.decoder.take());
    bridge.shown.clear();
    bridge.held.clear();
    bridge.tell_dropped();
}
