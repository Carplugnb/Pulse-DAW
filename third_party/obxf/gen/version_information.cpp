/*
 * sst-plugininfra - an open source library of plugin infrastructure
 * built by Surge Synth Team.
 *
 * Copyright 2018-2025, various authors, as described in the GitHub
 * transaction log.
 *
 * sst-plugininfra is released under the MIT License. It has subordinate
 * libraries with licenses as described in libs/
 *
 * All source in sst-plugininfra available at
 * https://github.com/surge-synthesizer/sst-plugininfra
 */

#include <sst/plugininfra/version_information.h>

static_assert("6c1d73f"[0] != '\0',
              "GIT_COMMIT_HASH not defined. Run cmake/git-version-functions.cmake commands to use "
              "this library");
namespace sst::plugininfra
{
// clang-format off
const char *VersionInformation::git_commit_hash{"6c1d73f"};
const char *VersionInformation::git_branch{"main"};
const char *VersionInformation::git_tag{""};
const char *VersionInformation::git_implied_display_version{"1.1.0"};

const char *VersionInformation::project_version_major{"1"};
const char *VersionInformation::project_version_minor{"1"};
const char *VersionInformation::project_version_patch{"0"};
const char *VersionInformation::project_version_tweak{"0"};
const char *VersionInformation::project_version{
    "1.1.0"};
const char *VersionInformation::project_version_and_hash{
    "1.1.06c1d73f"};

const char *VersionInformation::project_version_full{
    "1.1.00"};

const char *VersionInformation::cmake_source_dir{""};
const char *VersionInformation::cmake_binary_dir{""};
const char *VersionInformation::cmake_install_prefix{""};
const char *VersionInformation::cmake_compiler_id{"PocketDAW"};
const char *VersionInformation::cmake_compiler_version{""};
const char *VersionInformation::cmake_compiler{
    "PocketDAW-"};
const char *VersionInformation::cmake_system_name{""};

const char *VersionInformation::build_date{""};
const char *VersionInformation::build_year{""};
const char *VersionInformation::build_time{""};
const char *VersionInformation::build_host{""};
// clang-format on
} // namespace sst::plugininfra
