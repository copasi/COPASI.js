set -eu

# Builds the node module into dist-node and runs test/test_node.js on it.
# Used by CI (.github/workflows/emscripten.yml) and locally. Build settings
# come from the environment, see dev/em-build.sh.
export ENVIRONMENT=node
export INSTALL_PREFIX=dist-node

rm -rf $INSTALL_PREFIX

# execute the build script
./dev/em-build.sh

# copy test files
cp test/*.js $INSTALL_PREFIX

# run tests; locally including the large models (NF-kappaB, covid), which CI
# skips with COPASIJS_TEST_LARGE_MODELS=0 (ADR 0003 P1.4).
cd $INSTALL_PREFIX
COPASIJS_TEST_LARGE_MODELS="${COPASIJS_TEST_LARGE_MODELS:-1}" node test_node.js ../example_files/oscli.xml
