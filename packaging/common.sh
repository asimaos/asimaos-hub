#!/usr/bin/env bash
# Facts shared by Asima Hub's packaging scripts. Sourced, not run.
#
# The version comes from CMakeLists.txt. The source identity is a SHA-256 digest of the exact Hub
# code, Asima UI code and packaging inputs used for a build. It does not use a Git commit: an
# unrelated commit elsewhere in the monorepo must not reject a good build, while a changed or dirty
# input must. Each build manifest binds that identity to the artefact's own size and SHA-256, so
# the uploader refuses an old or altered file.
set -euo pipefail

hub_version() {
    sed -n 's/^project(asimaos-hub VERSION \([0-9.]*\).*/\1/p' "${HUB_ROOT}/CMakeLists.txt"
}

# The Asima UI source used by a build: the Hub's own copy when it has one, otherwise the shared
# desktop app's copy beside it.
hub_ui_root() {
    if [[ -f ${HUB_ROOT}/ui/CMakeLists.txt ]]; then
        printf '%s\n' "${HUB_ROOT}/ui"
    else
        printf '%s\n' "${HUB_ROOT}/../asimaos-files/asimaos-kde/apps/ui"
    fi
}

_hub_source_record() {
    local label=${1} relative=${2} path=${3} mode value
    [[ -e ${path} || -L ${path} ]] || return 0
    if [[ -L ${path} ]]; then
        mode=link
        value=$(readlink "${path}" | sha256sum | cut -d' ' -f1)
    else
        # A build must not depend on the checkout's umask: record the executable bit only.
        if [[ -x ${path} ]]; then mode=755; else mode=644; fi
        value=$(sha256sum "${path}" | cut -d' ' -f1)
    fi
    printf '%s\0%s\0%s\0%s\0' "${label}" "${relative}" "${mode}" "${value}"
}

_hub_source_file() {
    local label=${1} relative=${2} path=${3}
    [[ -f ${path} || -L ${path} ]] || return 0
    _hub_source_record "${label}" "${relative}" "${path}"
}

_hub_source_tree() {
    local label=${1} root=${2} path relative
    [[ -d ${root} ]] || return 0
    while IFS= read -r -d '' path; do
        relative=${path#"${root}/"}
        _hub_source_record "${label}" "${relative}" "${path}"
    done < <(find "${root}" \( -type f -o -type l \) -print0 | LC_ALL=C sort -z)
}

# A content identity for the inputs that make an Asima Hub artefact. It includes the selected
# Asima UI source, so a changed shared UI cannot be hidden by an unchanged Hub commit.
hub_source_identity() {
    local ui_root file
    ui_root=$(hub_ui_root)
    [[ -f ${ui_root}/CMakeLists.txt ]] \
        || { echo "packaging/common.sh: Asima UI not found at ${ui_root}" >&2; return 1; }
    {
        _hub_source_file hub CMakeLists.txt "${HUB_ROOT}/CMakeLists.txt"
        _hub_source_file hub LICENSE "${HUB_ROOT}/LICENSE"
        _hub_source_tree hub "${HUB_ROOT}/src"
        _hub_source_tree hub "${HUB_ROOT}/i18n"
        for file in "${HUB_ROOT}"/*.qml "${HUB_ROOT}"/*.desktop "${HUB_ROOT}"/*.metainfo.xml; do
            [[ -f ${file} ]] || continue
            _hub_source_file hub "$(basename "${file}")" "${file}"
        done
        for file in appimage.sh appimage.Containerfile windows.sh windows.Containerfile windows.nsi common.sh; do
            _hub_source_file packaging "${file}" "${HUB_ROOT}/packaging/${file}"
        done
        _hub_source_tree ui "${ui_root}"
    } | LC_ALL=C sort -z | sha256sum | cut -d' ' -f1
}

# write_build_manifest FORMAT OUTPUT-DIRECTORY ARTEFACT...
# Records the format, Hub version, source identity and each artefact's exact size and SHA-256.
write_build_manifest() {
    local format=${1} output=${2}
    shift 2
    local artifacts=("$@")
    local version source_id computed artefact size digest
    version=$(hub_version)
    [[ -n ${version} ]] || { echo "packaging/common.sh: no VERSION in CMakeLists.txt" >&2; exit 1; }
    ((${#artifacts[@]} > 0)) || { echo "packaging/common.sh: no artefact for the manifest" >&2; exit 1; }
    computed=$(hub_source_identity)
    source_id=${ASIMAOS_HUB_SOURCE_ID:-${computed}}
    [[ ${source_id} == "${computed}" ]] \
        || { echo "packaging/common.sh: the source identity changed while the build was running" >&2; exit 1; }
    [[ ${source_id} =~ ^[0-9a-f]{64}$ ]] \
        || { echo "packaging/common.sh: the source identity is not a SHA-256 digest" >&2; exit 1; }
    {
        printf 'format=%s\n' "${format}"
        printf 'version=%s\n' "${version}"
        printf 'source_id=%s\n' "${source_id}"
        for artefact in "${artifacts[@]}"; do
            [[ -f ${output}/${artefact} ]] \
                || { echo "packaging/common.sh: missing ${output}/${artefact}" >&2; exit 1; }
            size=$(stat -c '%s' "${output}/${artefact}")
            digest=$(sha256sum "${output}/${artefact}" | cut -d' ' -f1)
            printf 'artifact=%s\n' "${artefact}"
            printf 'artifact_size=%s\n' "${size}"
            printf 'artifact_sha256=%s\n' "${digest}"
        done
    } > "${output}/build-manifest.info"
}

hub_manifest_value() {
    local manifest=${1} key=${2}
    sed -n "s/^${key}=//p" "${manifest}" | head -n1
}

# The artefact blocks in a manifest: name, size and SHA-256, one tab-separated row each.
hub_manifest_artifacts() {
    local manifest=${1}
    awk -F= '
        $1 == "artifact" { name = $2; order[++count] = name }
        $1 == "artifact_size" { size[name] = $2 }
        $1 == "artifact_sha256" { hash[name] = $2 }
        END {
            for (i = 1; i <= count; i++) {
                name = order[i]
                if (!(name in size) || !(name in hash)) exit 2
                print name "\t" size[name] "\t" hash[name]
            }
        }
    ' "${manifest}"
}
