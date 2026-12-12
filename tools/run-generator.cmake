# Runs the recompiler (tools/recomp/ffdrecomp.py) and writes build/gen. Used by CMakeLists.txt (at configure time when
# the output is missing, and by the custom command that rebuilds it) and by the Makefile's gen targets:
#   cmake -DPY=<python> -DSRC=<source dir> -DOUT=<gen dir> -P tools/run-generator.cmake
# Stale funcs_NNN.c from an earlier run with more files are removed first (they would be compiled and clash).
file(GLOB _stale "${OUT}/funcs_*.c")
if(_stale)
  file(REMOVE ${_stale})
endif()
file(REMOVE "${OUT}/cov.c")  # only written by a coverage run (-DCOV=ON sets FFD_COVERAGE=1 for the generator)
if(COV)
  set(ENV{FFD_COVERAGE} 1)
else()
  unset(ENV{FFD_COVERAGE})
endif()
execute_process(
  COMMAND "${PY}" -I "${SRC}/tools/recomp/ffdrecomp.py" "${SRC}/orig/lib/arm64-v8a/libjniproxy.so"
          "${SRC}/analysis/functions.tsv" "${SRC}/analysis/jumptables.txt" "${OUT}"
  WORKING_DIRECTORY "${SRC}"
  RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "ffdrecomp.py failed (${_rc}); needs the venv: python3 -m venv .venv && "
                      ".venv/bin/pip install -r tools/recomp/requirements.txt, the game's lib in orig/ and "
                      "analysis/functions.tsv + analysis/jumptables.txt")
endif()
