#!/usr/bin/env bash
# Install the prepared files beneath the existing Nginx document root.
set -euo pipefail
umask 022

webroot=${1:?Missing document root}
archive=${2:?Missing upload archive}
archive_hash=${3:?Missing upload checksum}
release_id=${4:?Missing release ID}
action=${5:?Missing publish action}

if [[ ! $archive_hash =~ ^[a-f0-9]{64}$ || ! $release_id =~ ^[a-f0-9]{64}$ ]]; then
    echo "Invalid upload checksum or release ID" >&2
    exit 1
fi
if [[ ! -d $webroot || ! -f $archive || -L $archive ]]; then
    echo "Missing document root or upload archive" >&2
    exit 1
fi
if [[ $action != stage && $action != activate ]]; then
    echo "Unknown publish action" >&2
    exit 1
fi

site=$webroot/openclonk
releases=$site/releases
if [[ -L $site || -L $releases ]]; then
    echo "Refusing to publish through a symbolic link" >&2
    exit 1
fi
mkdir -p -- "$releases"
exec 9<"$site"
flock -x 9

index=$site/index.html
if [[ -L $index || (-e $index && ! -f $index) ]] ||
   { [[ -f $index ]] && ! grep -Eq 'data-openclonk-release="[a-f0-9]{64}"' "$index"; }; then
    echo "The existing OpenClonk path has an unmanaged index" >&2
    exit 1
fi

stage=$(mktemp -d "$releases/.incoming.XXXXXXXX")
case $stage in
    "$releases"/.incoming.*) ;;
    *) echo "Unexpected release staging directory" >&2; exit 1 ;;
esac
trap 'rm -rf -- "$stage"' EXIT
# Snapshot the upload in the private directory before checking and extracting it.
cp -- "$archive" "$stage/upload.tgz"
printf '%s  %s\n' "$archive_hash" "$stage/upload.tgz" | sha256sum --status -c -
tar --extract --gzip --file "$stage/upload.tgz" --directory "$stage" --no-same-owner --no-same-permissions
printf '%s  %s\n' "$release_id" "$stage/SHA256SUMS" | sha256sum --status -c -
grep -Fq "data-openclonk-release=\"$release_id\"" "$stage/index.html"
(cd "$stage/release" && sha256sum --status -c "$stage/SHA256SUMS")
chmod 644 "$stage/index.html"

destination=$releases/$release_id
if [[ -L $destination ]]; then
    echo "Refusing to publish through a release symlink" >&2
    exit 1
elif [[ -e $destination ]]; then
    (cd "$destination" && sha256sum --status -c "$stage/SHA256SUMS")
elif [[ $action == activate ]]; then
    echo "Stage the release before activating it" >&2
    exit 1
else
    mv -T -- "$stage/release" "$destination"
fi

# Swap the public entry point only after every new release file is in place.
if [[ $action == activate ]]; then
    mv -Tf -- "$stage/index.html" "$index"
    printf 'Published OpenClonk release %s\n' "$release_id"
else
    printf 'Staged OpenClonk release %s\n' "$release_id"
fi
