# releaseLinux.zsh - what every product's do-release-linux shares: the version, the staging folder, the checks on what
# was built and the archive. Sourced, not run. SynthLib/Docs/build.md, "Linux", says how a product uses it.
#
#   release_begin <Name> "$@"            the version from the same arguments as ./do-release, and the staging folder
#   release_app <folder> <program>...    tools/do-linux-app, each architecture into its own folder of the archive
#   release_plugins <folder>...          tools/do-linux-plugin, each bundle (both architectures) into the archive
#   release_pack                         $DIST/<Name>-<version>-linux.tar.gz
#
# Between them a product adds its own files to $STAGE/$ARCHIVE. Sets VERSION (V1.2.0), VERSION_CLEAN (1.2.0), NEW_TAG.
# A Linux build never checks for updates, so SYNTHLIB_RELEASE_BUILD is not set (synthlibUpdate has no Linux half yet).

RELEASE_TOOLS=${${(%):-%x}:A:h}

STAGE=""
trap '[[ -z $STAGE ]] || rm -rf "$STAGE"' EXIT    # here, not in release_begin: zsh runs a function's EXIT trap when it returns

release_error() { print -u2 "error: $1"; exit 1; }

release_begin() {
    PRODUCT=$1
    local bump=$2 latest latest_version major minor patch beta
    DIST=${${3:-$HOME/Desktop}:a}
    latest=$(git tag --list --sort=-v:refname 'V*' 2>/dev/null | head -1)
    NEW_TAG=""

    case $bump in
        major|minor|patch|beta|final)
            [[ -n $latest ]] || release_error "no existing V* tag to bump from; give a version: ./do-release-linux 0.1.0-beta.1"
            [[ $latest =~ '^[Vv]([0-9]+)\.([0-9]+)\.([0-9]+)(-beta\.([0-9]+))?$' ]] \
                || release_error "newest tag '$latest' is not V<n>.<n>.<n>[-beta.<n>]; give a version instead."
            major=$match[1]; minor=$match[2]; patch=$match[3]; beta=$match[5]

            case $bump in
                major) major=$(( major + 1 )); minor=0; patch=0; beta=${beta:+1} ;;
                minor) minor=$(( minor + 1 )); patch=0; beta=${beta:+1} ;;
                patch) patch=$(( patch + 1 )); beta=${beta:+1} ;;
                beta)  [[ -n $beta ]] || release_error "'$latest' is finished, so it has no -beta.n to bump; use patch, minor or major."
                       beta=$(( beta + 1 )) ;;
                final) beta="" ;;
            esac
            NEW_TAG="V$major.$minor.$patch${beta:+-beta.$beta}"
            git rev-parse -q --verify "refs/tags/$NEW_TAG" >/dev/null && release_error "tag $NEW_TAG already exists."
            VERSION=$NEW_TAG
            print "==> version $VERSION ($bump bump from $latest)" ;;

        "")
            [[ -n $latest ]] || release_error "no git tag found and no version given; try: ./do-release-linux beta"
            VERSION=$latest
            print "==> version $VERSION (reusing newest tag)" ;;

        *)
            [[ $bump =~ '^[Vv]?[0-9]+\.' ]] || release_error "'$bump' is not a bump keyword (major minor patch beta final) or a version."
            VERSION="V${bump#[Vv]}"
            print "==> version $VERSION (specified)" ;;
    esac

    [[ -z $(git status --porcelain 2>/dev/null) ]] || print -u2 "    WARNING: working tree has uncommitted changes"
    VERSION_CLEAN=${VERSION#[Vv]}
    SYNTHLIB_COMMIT=$(git -C $RELEASE_TOOLS describe --always --dirty --abbrev=12)
    print "==> SynthLib $SYNTHLIB_COMMIT"
    ARCHIVE="$PRODUCT-$VERSION_CLEAN-${RELEASE_PLATFORM:-linux}"    # AllAlike's do-release-mpc shares this part
    STAGE=$(mktemp -d)
    mkdir -p "$STAGE/$ARCHIVE"
}

# The right machine, or it will not start; and the version in it, or its About box says "development build"
release_check() {    # file, architecture
    local machine=$(file -b $1) expected='x86-64'
    [[ $2 == aarch64 ]] && expected='ARM aarch64'
    [[ $machine == *"ELF 64-bit"*"$expected"* ]] || release_error "$1 is not a $2 Linux build ($machine)"
    /usr/bin/grep -q -a -F -- "$VERSION_CLEAN" $1 || release_error "$VERSION_CLEAN is not in $1"
}

release_build() {    # a build script and its arguments; its output is shown only if it fails
    LINUX_VERSION=$RELEASE_VERSION_TEXT "$@" > "$STAGE/build.log" 2>&1 && return
    tail -25 "$STAGE/build.log" >&2
    release_error "the Linux build failed (log above)."
}

release_app() {
    local folder=${1:A} arch file; shift
    print "==> ${folder:t} for Linux (x86_64 + aarch64)"
    for arch in x86_64 aarch64; do rm -f $folder/build-linux-$arch/$1; done    # never an older one
    RELEASE_VERSION_TEXT=$VERSION release_build $RELEASE_TOOLS/do-linux-app $folder

    for arch in x86_64 aarch64; do
        release_check $folder/build-linux-$arch/$1 $arch
        mkdir -p "$STAGE/$ARCHIVE/$arch"
        for file in "$@"; do cp -Rp $folder/build-linux-$arch/$file "$STAGE/$ARCHIVE/$arch/"; done
    done
}

release_plugins() {
    local folders=(${@:A}) f bundle arch
    print "==> plug-ins for Linux (x86_64 + aarch64): ${(j:, :)${folders:t}}"
    RELEASE_VERSION_TEXT=${PLUGIN_VERSION_TEXT:-$VERSION_CLEAN} release_build $RELEASE_TOOLS/do-linux-plugin $folders

    for f in $folders; do
        bundle=$f/build/linux/${f:t}.vst3
        for arch in x86_64 aarch64; do release_check $bundle/Contents/$arch-linux/${f:t}.so $arch; done
        cp -Rp $bundle "$STAGE/$ARCHIVE/"
    done
}

# THIRD_PARTY.md: FreeType is linked in (its credit is mandatory) and the VST3 SDK's notice travels with a plug-in
release_plugin_licences() {
    local ftl=$RELEASE_TOOLS/../ThirdParty/freetype/docs/FTL.TXT sdk=${VST3_SDK:-$HOME/Documents/vst3sdk}/LICENSE.txt f
    for f in $ftl $sdk; do [[ -f $f ]] || release_error "$f is missing - a release must carry it (THIRD_PARTY.md)."; done
    mkdir -p "$STAGE/$ARCHIVE/Licences"
    cp $ftl "$STAGE/$ARCHIVE/Licences/FreeType FTL.txt"
    cp $sdk "$STAGE/$ARCHIVE/Licences/VST3 SDK LICENSE.txt"
}

release_read_me() {    # the product's own text on standard input, or a file; the build is named under it
    { cat "$@"; print "\n$PRODUCT $VERSION_CLEAN for Linux, built with SynthLib $SYNTHLIB_COMMIT"; } > "$STAGE/$ARCHIVE/Read Me First.txt"
}

release_pack() {
    local tarball="$DIST/$ARCHIVE.tar.gz"
    mkdir -p "$DIST"
    rm -f "$tarball"
    # Linux owners, not this Mac's; no AppleDouble files or extended attributes
    COPYFILE_DISABLE=1 tar -C "$STAGE" --uid 0 --gid 0 --uname root --gname root --no-xattrs --exclude '.DS_Store' \
        -czf "$tarball" "$ARCHIVE"
    print "\ndone: $tarball ($(du -h "$tarball" | cut -f1))"
    print "contents: $ARCHIVE/ with ${(j:, :)${(@f)$(ls "$STAGE/$ARCHIVE")}}"
    print "needs: glibc 2.31 or later, X11 (or XWayland), libGL, libasound"
}
