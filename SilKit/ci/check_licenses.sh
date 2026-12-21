#! /usr/bin/env sh

# SPDX-FileCopyrightText: 2024 Vector Informatik GmbH
#
# SPDX-License-Identifier: MIT

# Helper function to get the file list for the reuse tool
assemble_file_string()
{
    tmp=$(mktemp)
    filestring=""
    printf "%s\n" "$1" > "$tmp"
    while read line;
    do
        tmpString="$(echo "$line" | cut -d ':' -f 1)"
        filestring="$filestring $tmpString"
    done < "$tmp"

    echo $filestring
}

# Yes this is weird that we single out some directories and the include "."
# But the regex filters only work if more than one path is provided
result="$(licensecheck --check='\.c.*$|\.h.*$|\.py|CMakeLists.txt|\.sh' \
    --ignore='ThirdParty|.git|.clang-format' \
    --recursive -- ./SilKit/* ./Demos/* ./Utilities/* .)"

numfiles=$(echo "$result" | wc -l)
echo "Scanned $numfiles files"

# Policy: a file only needs an SPDX license identifier, e.g.
#   // SPDX-License-Identifier: MIT
# No SPDX-FileCopyrightText (author/copyright list) is required; authorship is
# recorded by the git history. licensecheck reports files carrying only the
# identifier line as UNKNOWN, so accept those here.
has_spdx_identifier()
{
    head -n 30 "$1" | grep -q 'SPDX-License-Identifier: MIT'
}

violations=""
unknown=$(echo "$result" | grep "UNKNOWN")
if [ -n "$unknown" ] ; then
    tmp=$(mktemp)
    printf "%s\n" "$unknown" > "$tmp"
    while IFS= read -r line;
    do
        file="$(echo "$line" | cut -d ':' -f 1)"
        if ! has_spdx_identifier "$file" ; then
            violations="${violations}${line}
"
        fi
    done < "$tmp"
    rm -f "$tmp"
    violations=$(printf "%s" "$violations")
fi

if [ -n "$violations" ] ; then
    numviolations=$(echo "$violations" | wc -l)
    echo "FAILURE: Found $numviolations files without proper license info!"
    echo "$violations"
    mfiles="$(assemble_file_string "$violations")"
    reuseMessage=$(cat << EOM
Add the SPDX license identifier as the first line of each of these files, e.g.:
// SPDX-License-Identifier: MIT     (C/C++)
# SPDX-License-Identifier: MIT      (CMake, Python, shell)
Files: $mfiles
EOM
)

    echo "$reuseMessage"
    exit 1
else
    echo "SUCCESS: All files have proper license info!"
    exit 0
fi
