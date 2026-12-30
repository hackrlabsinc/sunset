// Color profiles, through Little CMS.
#include "blob.h"
#include <math.h>

#if __has_include(<lcms2.h>)
#include <lcms2.h>
#if defined(__ELF__)
#pragma comment(lib, "lcms2")
#endif

// From numbers with `channels` of 16 bits each to sRGB with 16 bits. `is_inverted` is for the inks
// of some files, where 0 is full. Returns 0 if the profile doesn't fit.
uint64_t sunset_files_icc_open(const uint8_t *profile, size_t length, uint32_t channels, uint32_t is_inverted) {
    cmsHPROFILE from = cmsOpenProfileFromMem(profile, (cmsUInt32Number)length);
    if (!from) return 0;
    cmsUInt32Number type = 0;
    cmsColorSpaceSignature space = cmsGetColorSpace(from);
    if (space == cmsSigRgbData && channels == 3) type = TYPE_RGB_16;
    if (space == cmsSigGrayData && channels == 1) type = TYPE_GRAY_16;
    if (space == cmsSigCmykData && channels == 4) type = is_inverted ? TYPE_CMYK_16_REV : TYPE_CMYK_16;
    cmsHTRANSFORM transform = nullptr;
    cmsHPROFILE to = type ? cmsCreate_sRGBProfile() : nullptr;
    if (to) {
        transform = cmsCreateTransform(from, type, to, TYPE_RGB_16, INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOCACHE | cmsFLAGS_BLACKPOINTCOMPENSATION);
        cmsCloseProfile(to);
    }
    cmsCloseProfile(from);
    return (uint64_t)(uintptr_t)transform;
}

// The curves of video, as shares of a white with 203 nits. Brighter light is cut off.
static float video_light(uint32_t transfer, double x) {
    double light = x;
    if (transfer == 16) {
        double e = pow(x, 1.0 / 78.84375);
        light = pow(fmax(e - 0.8359375, 0.0) / (18.8515625 - 18.6875 * e), 1.0 / 0.1593017578125) * 10000.0 / 203.0;
    } else if (transfer == 18) {
        double scene = x <= 0.5 ? x * x / 3.0 : (exp((x - 0.55991073) / 0.17883277) + 0.28466892) / 12.0;
        light = pow(scene, 1.2) * 1000.0 / 203.0;
    } else if (transfer != 8) {
        light = x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4);
    }
    return (float)fmin(light, 1.0);
}

// Like `sunset_files_icc_open`, for RGB as ITU-T H.273 numbers it. Returns 0 if it isn't known.
uint64_t sunset_files_icc_open_video(uint32_t primaries, uint32_t transfer) {
    cmsCIExyYTRIPLE points = {{0.64, 0.33, 1.0}, {0.30, 0.60, 1.0}, {0.15, 0.06, 1.0}};
    if (primaries == 9) points = (cmsCIExyYTRIPLE){{0.708, 0.292, 1.0}, {0.170, 0.797, 1.0}, {0.131, 0.046, 1.0}};
    else if (primaries == 12) points = (cmsCIExyYTRIPLE){{0.680, 0.320, 1.0}, {0.265, 0.690, 1.0}, {0.150, 0.060, 1.0}};
    else if (primaries > 2) return 0;
    float table[4096];
    for (int i = 0; i < 4096; i++) table[i] = video_light(transfer, i / 4095.0);
    cmsToneCurve *curve = cmsBuildTabulatedToneCurveFloat(nullptr, 4096, table);
    cmsToneCurve *curves[3] = {curve, curve, curve};
    cmsHPROFILE from = cmsCreateRGBProfile(&(cmsCIExyY){0.3127, 0.3290, 1.0}, &points, curves);
    cmsHPROFILE to = cmsCreate_sRGBProfile();
    cmsHTRANSFORM transform = cmsCreateTransform(from, TYPE_RGB_16, to, TYPE_RGB_16, INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOCACHE);
    cmsCloseProfile(from);
    cmsCloseProfile(to);
    cmsFreeToneCurve(curve);
    return (uint64_t)(uintptr_t)transform;
}

// Several threads may use one transform.
void sunset_files_icc_apply(uint64_t handle, const uint16_t *in, size_t in_length, uint16_t *out, size_t out_length) {
    cmsDoTransform((cmsHTRANSFORM)(uintptr_t)handle, in, out, (cmsUInt32Number)(out_length / 3));
}

void sunset_files_icc_close(uint64_t handle) { cmsDeleteTransform((cmsHTRANSFORM)(uintptr_t)handle); }

#else
uint64_t sunset_files_icc_open(const uint8_t *profile, size_t length, uint32_t channels, uint32_t is_inverted) { return 0; }
uint64_t sunset_files_icc_open_video(uint32_t primaries, uint32_t transfer) { return 0; }
void sunset_files_icc_apply(uint64_t handle, const uint16_t *in, size_t in_length, uint16_t *out, size_t out_length) {}
void sunset_files_icc_close(uint64_t handle) {}
#endif
