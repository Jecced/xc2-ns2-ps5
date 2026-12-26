#!/usr/bin/env bash
# 固定上游提交。首次使用需要网络，也可预置干净的本地克隆。
set -euo pipefail
out=$(realpath -m "$1")
mkdir -p "$out"
fetch_codec() {
    local name=$1 tag=$2 rev=$3
    if [[ ! -e "$out/$name" ]]; then
        if [[ -n ${XC_MEDIA_MIRROR:-} ]]; then
            git clone --quiet --no-checkout --no-hardlinks --local "$(realpath "$XC_MEDIA_MIRROR/$name")" "$out/$name"
            git -C "$out/$name" checkout --quiet --detach "$rev"
        else
            git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$tag" \
                "https://github.com/xiph/$name.git" "$out/$name"
        fi
    fi
    if [[ $(git -C "$out/$name" rev-parse HEAD) != "$rev" ||
          -n $(git -C "$out/$name" status --porcelain --ignored) ]]; then
        echo "外部依赖 $name 的版本或状态异常" >&2
        exit 1
    fi
}
fetch_codec ogg v1.3.5 e1774cd77f471443541596e09078e78fdc342e4f
fetch_codec vorbis v1.3.7 0657aee69dec8508a0011f47f3b69d7538e9d262
