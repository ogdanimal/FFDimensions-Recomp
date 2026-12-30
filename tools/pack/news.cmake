# release-notes/v<version>.short.txt -> config/ffd_news.h: the version's own notes, for "What's new in this version" in the settings (src/host/newspage.c). The same file
# is signed and uploaded as NOTES.txt for the version before it (tools/ci/short-notes.py checks its letters and its length). A release's build stops when it is missing;
# any other build then has no such row.
#   include(<this>)  ffd_news(<repo root> <config dir> <version> <1 = a release>)
function(ffd_news ROOT CONFIG VERSION RELEASE)
  set(F "${ROOT}/release-notes/v${VERSION}.short.txt")
  set(OUT "")
  if(EXISTS "${F}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${F}")
    file(SIZE "${F}" SIZE)
    if(SIZE GREATER 4096)
      message(FATAL_ERROR "release-notes/v${VERSION}.short.txt: ${SIZE} bytes, 4096 at most")
    endif()
    file(READ "${F}" HEX HEX)  # as bytes: no letter gets lost, and nothing in the text can mean anything to CMake or C
    string(REGEX REPLACE "(..)" "0x\\1," OUT "${HEX}")
    string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n" OUT "${OUT}")
  elseif(RELEASE)
    message(FATAL_ERROR "release-notes/v${VERSION}.short.txt is missing: the notes the game shows about this version")
  else()
    message(STATUS "what's new: no release-notes/v${VERSION}.short.txt, so no row in the settings")
  endif()
  file(CONFIGURE OUTPUT "${CONFIG}/ffd_news.h" CONTENT "/* made by tools/pack/news.cmake from release-notes/v${VERSION}.short.txt */\nstatic const unsigned char k_ffd_news[] = {\n@OUT@0};\n#define FFD_NEWS ((const char *)k_ffd_news)\n" @ONLY)
endfunction()
