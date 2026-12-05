/*
 * Copyright (C) 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <sys/types.h>

#include <set>
#include <string>

namespace android::pc {

/*
 * The apps that must not get a hardware decoder, because they cannot show what it hands out (#125:
 * Facebook and Instagram show no video from Intel's tiled frames). Their MediaCodec then goes on to the
 * next decoder of the list, the software one. The names live in /vendor/etc/pc_hwvideo_blocklist.txt,
 * one package a line, so more apps are added there and nowhere in the code.
 */
class PcPackageBlocklist {
public:
    static PcPackageBlocklist &get();

    // The app (any user) behind this uid is one of the listed packages.
    bool isBlocked(uid_t uid) const;

    // The names of a list file: one a line, '#' starts a comment.
    static std::set<std::string> parseNames(const std::string &text);

    // Whether a line of packages.list ("name uid ...") gives this app id (no user) to a listed name.
    static bool isListed(const std::string &packagesList, const std::set<std::string> &names,
                         uid_t appId);

private:
    PcPackageBlocklist();

    const std::set<std::string> mNames;
};

}  // namespace android::pc
