#!/bin/bash -e
__DIR__=$(cd "$(dirname "$0")" || exit 1; pwd); [ -z "${__DIR__}" ] && exit 1
__PROJECT__="${__DIR__}/../"

if [ $# -ne 1 ] ; then
  printf "Usage:\n %s\n"  "work_dir"
  exit
fi

work_dir="${__DIR__}/$1"
build_dir="${LIBCAT_BUILD_DIR:-${__PROJECT__}/build}"
cache_file="${build_dir}/CMakeCache.txt"

#TODO: use CMake

if [ ! -f "${build_dir}/libcat.a" ]; then
  cmake -S "${__PROJECT__}" -B "${build_dir}" -DCMAKE_BUILD_TYPE=Debug -DLIBCAT_BUILD_TESTS=OFF
  cmake --build "${build_dir}" --target cat -j
fi

extra_cflags=()
extra_ldflags=(-ldl -pthread)

if [ -f "${cache_file}" ]; then
  grep -q '^LIBCAT_ENABLE_OPENSSL:BOOL=ON' "${cache_file}" && {
    extra_cflags+=(-DCAT_HAVE_OPENSSL=1)
    extra_ldflags+=(-lssl -lcrypto)
  }
  grep -q '^LIBCAT_USE_THREAD_KEY:BOOL=ON' "${cache_file}" && extra_cflags+=(-DCAT_USE_THREAD_KEY=1)
  grep -q '^LIBCAT_USE_THREAD_LOCAL:BOOL=ON' "${cache_file}" && extra_cflags+=(-DCAT_USE_THREAD_LOCAL=1)
  grep -q '^LIBCAT_ENABLE_ASAN:BOOL=ON' "${cache_file}" && {
    extra_cflags+=(-fsanitize=address)
    extra_ldflags+=(-fsanitize=address)
  }
  grep -q '^LIBCAT_ENABLE_TSAN:BOOL=ON' "${cache_file}" && {
    extra_cflags+=(-fsanitize=thread)
    extra_ldflags+=(-fsanitize=thread)
  }
else
  extra_cflags+=(-DCAT_HAVE_OPENSSL=1)
  extra_ldflags+=(-lssl -lcrypto)
fi

gcc \
-g \
-DHAVE_LIBCAT=1 \
-DCAT_DEBUG=1 \
-DCAT_MAGIC_BACKLOG=8192 \
-DCAT_MAGIC_PORT=9764 \
"${extra_cflags[@]}" \
-I "${__PROJECT__}/include" \
-I "${__PROJECT__}/include/cat" \
-I "${__PROJECT__}/deps/libuv/include" \
-I "${__PROJECT__}/deps/llhttp/include" \
-I "${__PROJECT__}/deps/multipart-parser-c" \
-I "${work_dir}" \
-c "${work_dir}/main.c" \
-o "${work_dir}/main.o"

gcc -g -o "${work_dir}/main" "${work_dir}/main.o" "${build_dir}/libcat.a" "${extra_ldflags[@]}"

ulimit -n 65536 2>/dev/null || true
"${work_dir}/main"
