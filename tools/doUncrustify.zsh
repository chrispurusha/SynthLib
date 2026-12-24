# doUncrustify.zsh - what the projects' do-uncrustify scripts share. Sourced, not run, from the project's folder:
#
#   format_sources src plugin tools              the C, C++ and Objective-C++ files in those folders
#   SKIP=(src/tiWaves.c) format_sources src      less these, which a program writes
#
# The rules are SynthLib/uncrustify.cfg, for every project. One file per call: uncrustify carries the spacing of a long
# table's rows over into the files that follow it.

FORMAT_CFG=${${(%):-%x}:A:h:h}/uncrustify.cfg

format_sources() {
    local dir f files
    for dir in "$@"; do
        files=($dir/*.(h|c|cpp|mm)(N))
        files=(${files:|SKIP})
        (( ${#files} )) || { echo "skipping $dir - no sources"; continue; }
        echo "uncrustify: $dir (${#files} files)"
        for f in $files; do
            grep -q 'Generated; do not edit' $f || uncrustify -q -c $FORMAT_CFG --no-backup $f
        done
    done
}
