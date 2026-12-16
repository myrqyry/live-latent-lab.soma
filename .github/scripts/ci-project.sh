# Sourced by the pinned obs-plugin-ci Linux caller driver.
ci_select_profile(){ :; }
ci_preserve_rust_home(){ :; }
ci_dependencies(){ :; }
ci_build(){
    [[ "$MODULE" == "$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["name"])' "$CI_ROOT/buildspec.json")" ]]
    cmake -S "$CI_ROOT" -B "$CI_BUILD" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=ON \
        -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_INSTALL_DATAROOTDIR=share \
        -Dlibobs_DIR="$CI_SDK/lib/cmake/libobs"
    cmake --build "$CI_BUILD" --parallel 2
}
ci_test(){
    ci_select_profile
    export MESA_SHADER_CACHE_DISABLE=true
    python3 "$CI_ROOT/tests/test_buildspec.py"
    python3 "$CI_ROOT/tests/test_dependency_cache.py"
    python3 "$CI_ROOT/tests/test_native_adapter.py"
    OBS_TEMPLATE_LIBOBS_DIR="$CI_SDK/lib/cmake/libobs" python3 "$CI_ROOT/tests/test_source_package.py"
    python3 "$CI_ROOT/tests/test_soma_layout.py"
    verify_ctest
}
ci_stage(){
    local installed base bin
    installed="$CI_WORK/installed"
    cmake --install "$CI_BUILD" --prefix "$installed"
    base="$CI_STAGE/$MODULE"
    bin="$base/bin/64bit"
    [[ "$CI_LAYOUT" != modern ]] || bin="$base"
    mkdir -p "$bin" "$base/data"
    cp "$installed/lib/obs-plugins/$MODULE.so" "$bin/$MODULE.so"
    cp -a "$installed/share/obs/obs-plugins/$MODULE/." "$base/data/"
    cp "$CI_ROOT/LICENSE" "$base/LICENSE"
    # Check staged content against source resources and execute the actual packaged module.
    diff -r "$CI_ROOT/data" "$base/data"
    cmp "$CI_ROOT/LICENSE" "$base/LICENSE"
    (cd "$CI_SDK" && xvfb-run -a "$CI_BUILD/soma-module-test" "$bin/$MODULE.so" "$base/data")
}
