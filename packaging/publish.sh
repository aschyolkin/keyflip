#!/usr/bin/env bash
# Only run in the trusted publish job after all four installation tests pass.
set -euo pipefail
cd "$1"
repo=$GITHUB_REPOSITORY
registry="ghcr.io/${repo,,}"
version=$(dpkg-deb -f ./keyflip_*_ubuntu24.04_amd64.deb Version)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
files=("keyflip_${version}_ubuntu24.04_amd64.deb" "keyflip_${version}_debian13_amd64.deb"
       "keyflip-$version-"*.x86_64.rpm "keyflip-$version-"*-x86_64.pkg.tar.zst)
[[ ${#files[@]} == 4 ]]
sha256sum "${files[@]}" > SHA256SUMS
for file in "${files[@]}"; do
    sha256sum "$file" | cmp - "$file.sha256"
done
files+=(SHA256SUMS)

# Never move a version tag. Later commits at the same version get separate previews.
tag="v$version"
flags=()
tag_ref() {
    gh api "repos/$repo/git/matching-refs/tags/$1" --jq ".[] | select(.ref == \"refs/tags/$1\") | .ref"
}
if [[ $GITHUB_REF == refs/heads/main ]]; then
    head=$(gh api "repos/$repo/commits/main" --jq .sha)
    if [[ $head != "$GITHUB_SHA" ]]; then
        echo "main advanced, skipping publication of an older build"
        exit 0
    fi
    ref=$(tag_ref "$tag")
    if [[ -n $ref ]]; then
        original=$(gh api "repos/$repo/commits/$tag" --jq .sha)
        if [[ $original != "$GITHUB_SHA" ]]; then
            tag="build-$version-${GITHUB_SHA:0:12}"
            ref=$(tag_ref "$tag")
            flags+=(--prerelease --latest=false)
        fi
    fi
    if [[ -z $ref ]]; then
        gh api "repos/$repo/git/refs" -f ref="refs/tags/$tag" -f sha="$GITHUB_SHA" --silent
    fi
else
    [[ $GITHUB_REF == "refs/tags/$tag" ]]
fi
original=$(gh api "repos/$repo/commits/$tag" --jq .sha)
[[ $original == "$GITHUB_SHA" ]]

# If a previous run published the release but failed at GHCR, reuse its exact bytes.
if gh release view "$tag" --repo "$repo" >/dev/null; then
    gh release download "$tag" --repo "$repo" --dir published
    cd published
else
    gh release create "$tag" --repo "$repo" --verify-tag \
        --title "KeyFlip $tag" --generate-notes "${flags[@]}" "${files[@]}"
fi
sha256sum "${files[@]:0:4}" | cmp - SHA256SUMS

echo "$GH_TOKEN" | oras login ghcr.io --username "$GITHUB_ACTOR" --password-stdin
oras push "$registry:$tag" --artifact-type application/vnd.keyflip.packages.v1 \
    --annotation "org.opencontainers.image.source=$GITHUB_SERVER_URL/$repo" \
    --annotation "org.opencontainers.image.revision=$GITHUB_SHA" \
    --annotation "org.opencontainers.image.version=$tag" \
    --annotation "org.opencontainers.image.licenses=AGPL-3.0-only" \
    --annotation "org.opencontainers.image.description=KeyFlip packages for Ubuntu, Debian, Fedora and Arch Linux (x86_64)" \
    "${files[@]}"
oras pull "$registry:$tag" -o verify
(cd verify && sha256sum "${files[@]:0:4}" | cmp - SHA256SUMS)
cmp SHA256SUMS verify/SHA256SUMS
if [[ $GITHUB_REF == refs/heads/main ]]; then
    head=$(gh api "repos/$repo/commits/main" --jq .sha)
    if [[ $head == "$GITHUB_SHA" ]]; then
        oras tag "$registry:$tag" main
    fi
fi
if [[ $tag == v* ]]; then
    latest=$(gh api "repos/$repo/releases/latest" --jq .tag_name)
    if [[ $latest == "$tag" ]]; then
        oras tag "$registry:$tag" latest
    fi
fi
