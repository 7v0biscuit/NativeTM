# The window: picture placement (always built) and, with NATIVETM_WINDOW, the
# SDL3 window itself.
add_library(nativetm_window_fit STATIC window_fit.c pad_map.c pacer.c audio_sync.c frame_stats.c)
target_include_directories(nativetm_window_fit PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(NATIVETM_WINDOW)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  # SDL stops when X11 is present but one of its optional extensions is not;
  # switch off just the missing ones so the build works on any Linux setup.
  if(UNIX AND NOT APPLE)
    include(CheckIncludeFile)
    foreach(pair XCURSOR:X11/Xcursor/Xcursor.h XINPUT:X11/extensions/XInput2.h
                 XFIXES:X11/extensions/Xfixes.h XRANDR:X11/extensions/Xrandr.h
                 XSCRNSAVER:X11/extensions/scrnsaver.h XSHAPE:X11/extensions/shape.h
                 XSYNC:X11/extensions/sync.h XTEST:X11/extensions/XTest.h)
      string(REPLACE ":" ";" pair "${pair}")
      list(GET pair 0 ext)
      list(GET pair 1 header)
      check_include_file(${header} NATIVETM_HAVE_X11_${ext})
      if(NOT NATIVETM_HAVE_X11_${ext})
        set(SDL_X11_${ext} OFF CACHE BOOL "" FORCE)
      endif()
    endforeach()
  endif()
  FetchContent_Declare(sdl3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.20
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(sdl3)
  add_library(nativetm_window STATIC window.c)
  target_link_libraries(nativetm_window PUBLIC nativetm_window_fit PRIVATE nativetm_gpu SDL3::SDL3-static)
endif()
