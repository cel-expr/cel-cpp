# Copyright 2026 Google LLC
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     https://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

"""Compatibility forwarding rule for migrated cel-cpp packages."""

load(
    "@rules_cc//cc:find_cc_toolchain.bzl",
    "find_cc_toolchain",
    "use_cc_toolchain",
)
load("@rules_cc//cc/common:cc_common.bzl", "cc_common")
load("@rules_cc//cc/common:cc_info.bzl", "CcInfo")

def _header_guard(pkg, rel_path):
    full = (pkg + "/" + rel_path) if pkg else rel_path
    chars = []
    for i in range(len(full)):
        c = full[i]
        if c.isalnum():
            chars.append(c.upper())
        else:
            chars.append("_")
    return "CEL_CPP_COMPAT_" + "".join(chars) + "_"

def _repo_relative_path(hdr):
    short_path = hdr.short_path
    if short_path.startswith("../"):
        rest = short_path[3:]
        slash = rest.find("/")
        if slash == -1:
            fail("Unexpected external-repo header short_path: %s" % short_path)
        short_path = rest[slash + 1:]
    if "/../" in short_path:
        fail("cel_compat_cc_library does not support parent-traversal headers: %s" % short_path)
    if "/_virtual_includes/" in short_path or short_path.startswith("_virtual_includes/"):
        fail("cel_compat_cc_library does not support virtual-include headers: %s" % short_path)
    return short_path

def _relative_header_path(repo_rel, impl_pkg):
    if impl_pkg and repo_rel.startswith(impl_pkg + "/"):
        return repo_rel[len(impl_pkg) + 1:]
    slash = repo_rel.rfind("/")
    if slash != -1:
        return repo_rel[slash + 1:]
    return repo_rel

def _cel_compat_cc_library_impl(ctx):
    impl = ctx.attr.implementation
    impl_cc_info = impl[CcInfo]
    direct_hdrs = impl_cc_info.compilation_context.direct_public_headers

    generated_hdrs = []
    if direct_hdrs and impl.label.package != ctx.label.package:
        seen_rel_paths = {}
        impl_pkg = impl.label.package
        for hdr in direct_hdrs:
            repo_rel = _repo_relative_path(hdr)
            rel_path = _relative_header_path(repo_rel, impl_pkg)
            if rel_path in seen_rel_paths:
                fail(
                    "cel_compat_cc_library %s has duplicate relative header path %r from %s and %s." % (
                        ctx.label,
                        rel_path,
                        seen_rel_paths[rel_path],
                        hdr.short_path,
                    ),
                )
            seen_rel_paths[rel_path] = hdr.short_path
            out = ctx.actions.declare_file(rel_path)
            guard = _header_guard(ctx.label.package, rel_path)
            ctx.actions.write(
                output = out,
                content = "\n".join([
                    "// Generated forwarding header for %s." % impl.label,
                    "#ifndef %s" % guard,
                    "#define %s" % guard,
                    "",
                    "#include \"%s\"  // IWYU pragma: export" % repo_rel,
                    "",
                    "#endif  // %s" % guard,
                    "",
                ]),
            )
            generated_hdrs.append(out)

    validation_artifacts = None
    if generated_hdrs:
        cc_toolchain = find_cc_toolchain(ctx)
        feature_configuration = cc_common.configure_features(
            ctx = ctx,
            cc_toolchain = cc_toolchain,
            requested_features = ctx.features,
            unsupported_features = ctx.disabled_features,
        )
        compilation_context, _ = cc_common.compile(
            name = ctx.label.name,
            actions = ctx.actions,
            feature_configuration = feature_configuration,
            cc_toolchain = cc_toolchain,
            public_hdrs = generated_hdrs,
            compilation_contexts = [impl_cc_info.compilation_context],
        )
        validation_artifacts = getattr(compilation_context, "validation_artifacts", None)
        merged_cc_info = cc_common.merge_cc_infos(
            direct_cc_infos = [
                CcInfo(compilation_context = compilation_context),
                impl_cc_info,
            ],
        )
    else:
        merged_cc_info = cc_common.merge_cc_infos(
            direct_cc_infos = [impl_cc_info],
        )

    providers = [
        DefaultInfo(
            files = depset(
                generated_hdrs,
                transitive = [impl[DefaultInfo].files],
            ),
            runfiles = impl[DefaultInfo].default_runfiles,
        ),
        merged_cc_info,
        coverage_common.instrumented_files_info(
            ctx = ctx,
            dependency_attributes = ["implementation"],
        ),
    ]
    if validation_artifacts != None:
        providers.append(OutputGroupInfo(_validation = validation_artifacts))
    return providers

cel_compat_cc_library = rule(
    doc = (
        "Deprecated C++ forwarding rule for legacy root cel-cpp targets. " +
        "Synthesizes build-time forwarding headers for `implementation`'s " +
        "direct public headers and re-exports its `CcInfo`."
    ),
    implementation = _cel_compat_cc_library_impl,
    attrs = {
        "implementation": attr.label(
            doc = "Canonical target under //cel-cpp/... to forward.",
            mandatory = True,
            providers = [CcInfo],
        ),
    },
    fragments = ["cpp"],
    provides = [
        CcInfo,
        DefaultInfo,
    ],
    toolchains = use_cc_toolchain(),
)
