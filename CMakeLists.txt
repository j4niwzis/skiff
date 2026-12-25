cmake_minimum_required(VERSION 4.1.1 FATAL_ERROR)

include(${CMAKE_CURRENT_LIST_DIR}/cmake/import-std.cmake)
set(CMAKE_CXX_EXTENSIONS OFF)

# skiff -- a small retained-mode UI framework on Skia, drawing on the CPU
# (software rasterisation) or the GPU (Ganesh on GL); screens written as
# reacl-c writes them.
#
#   skiff.web    the HTML backend: nodes that are the page's elements, laid
#                out by the browser and bound to a model as the scene's are
#   skiff.core   what every backend shares, with no Skia in it: the words a
#                tree is written in, its events and semantics, a node of any
#                type by the table of its type; skiff.bind is built on it
#   skia         a module wrapper over the Skia headers, so nothing else in
#                the tree needs a global module fragment
#   skiff.paint  the font stack with fallbacks, the canvas painter, easings
#   skiff.scene  the scene graph: anchors, origins, relative and automatic
#                sizing, transforms, hit testing, damage tracking
#   skiff.nodes  the drawables built on it: boxes, text, sprites, flows,
#                scroll and cached containers, clickable areas
#
# Nothing in here knows what program it draws for. This is meant to
# be lifted into a repository of its own; keeping it as a project rather than
# a directory is what makes that a move rather than a rewrite.

# Where Skia comes from, and everything else this needs.
#
# cmake-everywhere answers find_package: from the machine when the machine
# has the library, and from a pinned source when it does not. Named before
# project(), because that is the only place a dependency provider may be
# installed from -- and only when nothing is answering already, which is the
# case where this library is being built inside somebody else's build and
# that build brought its own.
if(NOT COMMAND cme_declare_port AND NOT CMAKE_PROJECT_TOP_LEVEL_INCLUDES)
  set(CMAKE_PROJECT_TOP_LEVEL_INCLUDES ${CMAKE_CURRENT_LIST_DIR}/cmake/get_cme.cmake)
endif()

project(
  skiff
  VERSION 0.1.0
  LANGUAGES CXX
)

# CMAKE_PROJECT_TOP_LEVEL_INCLUDES is read by the top-level project() call
# and by no other, so a build configured from a subdirectory of this has no
# provider and no sign of it: find_package(Skia) then falls through to
# whatever the machine happens to have, in whatever shape, and what finally
# says something is a compiler error about Skia rather than about this.
if(NOT COMMAND cme_provider)
  message(FATAL_ERROR
    "cmake-everywhere is not installed in this build, so nothing answers "
    "find_package(Skia). CMAKE_PROJECT_TOP_LEVEL_INCLUDES is only read by "
    "the top-level project() call: configure this directory, and not a "
    "subdirectory of it.")
endif()

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR "In-source builds not allowed.")
endif()

# What of skiff is built: all of it, or skiff.model alone. Off, there is
# nothing here that draws -- no Skia, no splice, no scene -- and what is built
# and installed is skiff::model: the state of a program and its rules, for a
# build that keeps that state with no window to show it in (a program's
# headless parts, its tests, a command-line copy of it).
option(SKIFF_UI "Build the scene, the nodes and their binding, on Skia; off, skiff.model alone" ON)
# The scene's types from Skia, or from skiff's own stand-in for them
# (src/skia_lite.cc): the geometry for real, a canvas that keeps its matrix
# and its clip and draws nothing, faces all of one width, no codecs. Off, the
# scene is laid out, bound, hit-tested, damaged and animated with no Skia on
# the machine -- its tests, where Skia is not; nothing is drawn, and nothing
# is installed.
option(SKIFF_SKIA "With SKIFF_UI: the scene on Skia; off, on skiff's own stand-in for its types, drawing nothing" ON)

if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  set(SKIFF_EMSCRIPTEN TRUE)
else()
  set(SKIFF_EMSCRIPTEN FALSE)
endif()

# Skia, by the components this library actually reads: it decodes and encodes
# both of those formats, and its font stack is FreeType's. Which GPU backend
# there is -- Ganesh on GL, Graphite on Vulkan, or none -- is not asked for
# here, because this library draws through the canvas and makes no context of
# its own. The program that draws asks for the backend it wants, and a
# program built together with this one is what decides.
#
# A copy of this built on its own has no such program to ask, and what it is
# compiled against is what its consumers get: the module that wraps Skia's
# headers names Ganesh only where the Skia it links has one, so a build that
# is going to be installed and drawn through says which backend that Skia is
# expected to have. Whoever packages this knows -- it is the Skia they are
# packaging beside it.
set(SKIFF_SKIA_COMPONENTS "" CACHE STRING
    "Backend components to ask Skia for, for a copy built on its own")
# What of skiff is built, by component, the way a consumer asks for it:
#
#   cme_find_package(skiff COMPONENTS gl fontmgr-directory png jpeg text-shaping)
#
# Each but text-shaping is one of Skia's features that skiff draws or decodes
# with, asked of Skia only where it is asked of skiff -- so that a Skia
# without it, a system's, is taken as it is, its code left out by Skia's own
# defines. The components are declared below as cme features, so that a
# consumer's COMPONENTS reach this file as CME_FEATURES_skiff; SKIFF_COMPONENTS
# says the same by hand. A build that asks for nothing decodes PNG and JPEG.
set(skiff_components png jpeg gif webp gl fontmgr-directory text-shaping)
if(COMMAND cme_port_feature)
  # Each says which of Skia's features it needs, where a description of
  # skiff is read before skiff is: a build resolves what a port depends on
  # before it reads the port's tree, and a Skia taken for less than was asked
  # of skiff is taken for good -- skiff's own ask for gif, a moment later, is
  # answered by the copy already in the build.
  cme_port_feature(skiff png SUMMARY "PNG, decoded and encoded through Skia"
    DEPENDS "skia[png]")
  cme_port_feature(skiff jpeg SUMMARY "JPEG, decoded and encoded through Skia"
    DEPENDS "skia[jpeg]")
  cme_port_feature(skiff gif SUMMARY "GIF, animated too, decoded through Skia's Wuffs"
    DEPENDS "skia[gif]")
  cme_port_feature(skiff webp SUMMARY "WebP, animated too, decoded through Skia's libwebp"
    DEPENDS "skia[webp]")
  cme_port_feature(skiff gl SUMMARY "Drawing on the GPU, through Skia's Ganesh on GL"
    DEPENDS "skia[gl]")
  cme_port_feature(skiff fontmgr-directory SUMMARY "The fonts read from a directory of them"
    DEPENDS "skia[fontmgr-directory]")
  cme_port_feature(skiff text-shaping
    SUMMARY "Text shaped with HarfBuzz and laid out by Unicode's rules with alef (C++26)")
endif()
set(SKIFF_COMPONENTS "" CACHE STRING
    "The components of skiff to build, as a list; empty for png and jpeg")
set(skiff_asked ${SKIFF_COMPONENTS})
if(DEFINED CME_FEATURES_skiff)
  list(APPEND skiff_asked ${CME_FEATURES_skiff})
endif()
list(REMOVE_DUPLICATES skiff_asked)
foreach(component IN LISTS skiff_asked)
  if(NOT component IN_LIST skiff_components)
    message(FATAL_ERROR "skiff has no component ${component}; it has ${skiff_components}")
  endif()
endforeach()
if(NOT skiff_asked)
  set(skiff_asked png jpeg)
endif()
# Skia's components: freetype always, for text, and those asked for.
set(skiff_skia_components freetype ${skiff_asked})
list(REMOVE_ITEM skiff_skia_components text-shaping)
set(SKIFF_TEXT_SHAPING OFF)
if("text-shaping" IN_LIST skiff_asked AND SKIFF_SKIA)
  set(SKIFF_TEXT_SHAPING ON)
endif()
if(SKIFF_UI AND SKIFF_SKIA)
find_package(Skia REQUIRED
             COMPONENTS ${skiff_skia_components} ${SKIFF_SKIA_COMPONENTS})

# Shaped text, where text-shaping is asked for: HarfBuzz for glyphs, alef
# for Unicode's rules -- bidirectional runs, line breaks, characters. Not by
# default: alef is C++26, so a build with this is too, and a program on C++23
# keeps drawing text as before, one face's run at a time.
# The one alef, here and in the installed copy's config.
set(skiff_alef_tag fffad9b65df34a79a38acea67555e6e6c5ce30a9)
if(SKIFF_TEXT_SHAPING)
  cme_declare_port(NAME alef PROVIDES alef
    GITHUB_REPOSITORY j4niwzis/alef
    GIT_TAG ${skiff_alef_tag}
    LICENSE AGPL-3.0-only
    TARGETS alef)
  cme_options(alef "ALEF_TESTS OFF")
  cme_find_package(alef COMPONENTS grapheme line bidi REQUIRED)
  # A machine's HarfBuzz through pkg-config, read once. The config file it
  # installs makes its targets again each time it is read, and a provider
  # that looks at a system package before answering with it reads it twice
  # -- an error about targets that exist. Without one on the machine, the
  # port builds it from its source, which reads no such file.
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(skiff_harfbuzz QUIET IMPORTED_TARGET GLOBAL harfbuzz)
  endif()
  if(TARGET PkgConfig::skiff_harfbuzz)
    set(skiff_harfbuzz_target PkgConfig::skiff_harfbuzz)
  else()
    if(NOT TARGET harfbuzz::harfbuzz)
      cme_find_package(harfbuzz REQUIRED)
    endif()
    set(skiff_harfbuzz_target harfbuzz::harfbuzz)
  endif()
endif()

# GL, where the Skia this links has a Ganesh in it. Nothing here calls a GL
# function: the header is included for the constant that names a texture
# format, and the libraries are on the interface because a program drawing
# through Ganesh needs them. A Skia built for Graphite on Vulkan and nothing
# else needs none of it, and a machine with such a Skia need not have GL
# development files at all -- so this is looked for rather than demanded, and
# what is not there is not linked.
if(ANDROID)
  find_library(SKIFF_EGL_LIBRARY NAMES EGL)
  find_library(SKIFF_GLES_LIBRARY NAMES GLESv3 GLESv2)
elseif(NOT SKIFF_EMSCRIPTEN)
  find_package(OpenGL)
endif()
endif()

# The primary interface unit first, then its partitions. Globbed per
# directory rather than recursively, so that adding a drawable is adding a
# file and nothing else.
file(GLOB skiff_node_partitions CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/nodes/*.cc")

# skiff.wire: internal retained-mode binary UI protocol over bolt (C++26).
option(SKIFF_WIRE "Build skiff.wire retained-mode binary protocol over bolt" OFF)

# The standard skiff is built as: C++26 where text is shaped (alef is
# C++26), skiff.wire is enabled (bolt is C++26), or the build asks for it,
# C++23 otherwise. An aggregate's members
# -- a node's parts, a style's declarations -- are walked by the language's
# binding packs on C++26, by Boost.PFR (as a module) on C++23: the one
# module, skiff.aggregate, from one file or the other.
if(SKIFF_TEXT_SHAPING OR SKIFF_WIRE OR (DEFINED CMAKE_CXX_STANDARD AND CMAKE_CXX_STANDARD GREATER_EQUAL 26))
  set(skiff_cxx_standard 26)
  set(skiff_aggregate ${CMAKE_CURRENT_SOURCE_DIR}/src/aggregate/packs.cc)
else()
  set(skiff_cxx_standard 23)
  set(skiff_aggregate ${CMAKE_CURRENT_SOURCE_DIR}/src/aggregate/pfr.cc)
  # The module of Boost.PFR imports std, and CMake gives a target the std
  # module only at C++23 or later: its own target asks for C++20, so the
  # standard it is built at is said here, before it is made.
  if(NOT DEFINED CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 23)
  endif()
  cme_find_package(Boost COMPONENTS pfr[modules] REQUIRED)
endif()

# skiff.model: what a program shows, in one place -- the parts of its state
# found by their types, the edits that change them, the events taken by the
# scopes they are sent in. A library of its own, with nothing under it but
# the standard library and skiff.aggregate (and, on C++23, Boost.PFR, which
# that walks members with): a program's state and its rules are tested
# without a window, a Skia, or a scene. skiff.aggregate is built here, and
# skiff has it from here. skiff.bind, in skiff, binds a scene's nodes to it.
add_library(skiff_model STATIC)
add_library(skiff::model ALIAS skiff_model)
set_target_properties(skiff_model PROPERTIES
  EXPORT_NAME model CXX_STANDARD ${skiff_cxx_standard})
target_compile_features(skiff_model PUBLIC cxx_std_${skiff_cxx_standard})
# Its partitions, one directory each, as the nodes' are.
file(GLOB skiff_model_partitions CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/model/*.cc")
file(GLOB skiff_bind_partitions CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/bind/*.cc")
file(GLOB skiff_compose_partitions CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/compose/*.cc")
target_sources(skiff_model PUBLIC
  FILE_SET CXX_MODULES FILES ${skiff_aggregate}
                             ${CMAKE_CURRENT_SOURCE_DIR}/src/model.cc
                             ${skiff_model_partitions})
if(skiff_cxx_standard LESS 26)
  # In this build only, as for skiff below: an installed copy finds Boost's
  # pfr again, in its config.
  target_link_libraries(skiff_model PUBLIC $<BUILD_INTERFACE:Boost::pfr>)
endif()

# Under Emscripten: exceptions always; threads and SIMD where the program
# wants them -- a scene drawing on a worker does, a page of controls does
# not, and a page without threads needs no cross-origin isolation to run.
option(SKIFF_EMSCRIPTEN_THREADS "Under Emscripten, build with -pthread and -msimd128" ON)
# One set of flags for every unit of a build, said where it is configured:
# a target compiled with others -- the same flag twice is another string --
# has CMake make another std module for it, and a unit that imports modules
# made over two of them is one clang does not get through. What is missing
# is added here, for skiff's own; a program of its own compiled without it
# would not be one build with skiff, and is told so.
if(SKIFF_EMSCRIPTEN)
  if(SKIFF_EMSCRIPTEN_THREADS)
    set(skiff_emscripten_flags -fexceptions -pthread -msimd128)
  else()
    set(skiff_emscripten_flags -fexceptions)
  endif()
  set(skiff_emscripten_missing)
  foreach(flag IN LISTS skiff_emscripten_flags)
    if(NOT " ${CMAKE_CXX_FLAGS} " MATCHES " ${flag} ")
      list(APPEND skiff_emscripten_missing ${flag})
    endif()
  endforeach()
  if(skiff_emscripten_missing)
    string(JOIN " " skiff_emscripten_missing_joined ${skiff_emscripten_missing})
    message(WARNING "skiff under Emscripten: configure with CMAKE_CXX_FLAGS holding \"${skiff_emscripten_missing_joined}\" "
                    "-- added for skiff alone, they make its units another std module than the program's")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${skiff_emscripten_missing_joined}")
  endif()
endif()

# splice: the variant and the visiting skiff's nodes, events and styles are
# made of. C++23 is all it needs; it takes this build's standard. Its step
# count is alef's where alef is built beside it, so that they share one std.
if(DEFINED ALEF_CONSTEXPR_STEPS)
  set(SPLICE_CONSTEXPR_STEPS ${ALEF_CONSTEXPR_STEPS} CACHE STRING
    "clang's -fconstexpr-steps for splice, as alef's")
endif()
# The one splice, here and in the installed copy's config.
set(skiff_splice_tag 477464d7aa200fec2aebce5daed40a6dbcbb07b1)
cme_declare_port(NAME splice PROVIDES splice
  GITHUB_REPOSITORY j4niwzis/splice
  GIT_TAG ${skiff_splice_tag}
  VERSION 0.4
  LICENSE GPL-3.0-only
  TARGETS splice)
cme_options(splice "SPLICE_TESTS OFF")
cme_find_package(splice 0.4 REQUIRED)

# skiff.core and skiff.bind: what every backend shares -- the vocabulary a
# tree is written in, the events it is sent and the semantics it exposes, the
# host's work, a node of any type seen through the table of its type -- and
# the binding of a tree to a model through it. Nothing of Skia in it: a
# program's model, its tree's protocol and the binding between them are
# built and tested without a window, and compiled for a browser, where what
# draws is the page. skiff below links it; a backend that is not Skia's
# links it instead.
add_library(skiff_core STATIC)
add_library(skiff::core ALIAS skiff_core)
set_target_properties(skiff_core PROPERTIES
  EXPORT_NAME core CXX_STANDARD ${skiff_cxx_standard})
target_compile_features(skiff_core PUBLIC cxx_std_${skiff_cxx_standard})
target_sources(skiff_core PUBLIC
  FILE_SET CXX_MODULES FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/core.cc
                             ${CMAKE_CURRENT_SOURCE_DIR}/src/layout.cc
                             ${CMAKE_CURRENT_SOURCE_DIR}/src/bind.cc
                             ${skiff_bind_partitions})
target_link_libraries(skiff_core PUBLIC $<BUILD_INTERFACE:splice>)
target_link_libraries(skiff_core PUBLIC skiff_model)
if(skiff_cxx_standard LESS 26)
  target_link_libraries(skiff_core PUBLIC $<BUILD_INTERFACE:Boost::pfr>)
endif()
# Outside a release build, the walks over a tree see each child through an
# AnyNode (scene.cc, kErasedWalks): made once, not per type of node. Off,
# every build walks its tree statically, as a release build does.
# The same debug mode combines model changes into one binding walk, avoiding
# a separate specialization of the whole tree for each tracked model path.
option(SKIFF_ERASE_WALKS "Outside a release build, walk every child through an AnyNode" ON)
target_compile_definitions(skiff_core PUBLIC
  $<$<AND:$<BOOL:${SKIFF_ERASE_WALKS}>,$<NOT:$<CONFIG:Release>>>:SKIFF_ERASED_WALKS>)
# The layout's reports -- what it put past the edge of its parent, two ways
# of sizing one axis -- and the names of the views SKIFF_NAMED names, which
# they are told with. Off, none of it is in the binary: no reports, no
# names (a view's viewName() is empty, and the page writes no data-view).
option(SKIFF_LAYOUT_REPORTS "Report the layout's overflows and sizing conflicts, and keep SKIFF_NAMED views' names" ON)
if(NOT SKIFF_LAYOUT_REPORTS)
  target_compile_definitions(skiff_core PUBLIC SKIFF_NO_LAYOUT_REPORTS)
endif()
# And outside a release build, the model's edits and looks go through its
# runtime layer (skiff.model:schema): nothing made for each place's path.
# Outside a release build every combinator erases what it returns
# (compose::Held); this keeps them concrete with the walks still erased: for
# skiff's own tests, which call a widget's members on what made it.
option(SKIFF_CONCRETE_COMBINATORS "Keep what combinators return concrete outside a release build" OFF)
target_compile_definitions(skiff_core PUBLIC $<$<BOOL:${SKIFF_CONCRETE_COMBINATORS}>:SKIFF_CONCRETE_COMBINATORS>)
# SKIFF_NAMED, a macro: a header, as a module cannot export one. The core's
# rather than the scene's: it names a view over whichever backend's Named the
# build says (SKIFF_NAMED_BASE), so every consumer of skiff.core has it.
target_sources(skiff_core PUBLIC FILE_SET HEADERS BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/include FILES ${CMAKE_CURRENT_SOURCE_DIR}/include/skiff/named.h)

if(SKIFF_UI)
if(SKIFF_SKIA)
  set(skiff_skia_module ${CMAKE_CURRENT_SOURCE_DIR}/src/skia.cc)
else()
  set(skiff_skia_module ${CMAKE_CURRENT_SOURCE_DIR}/src/skia_lite.cc)
endif()
set(skiff_sources
  ${skiff_skia_module}
  ${CMAKE_CURRENT_SOURCE_DIR}/src/paint.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene.cc
  ${CMAKE_CURRENT_SOURCE_DIR}/src/nodes.cc
  ${skiff_node_partitions}
  ${CMAKE_CURRENT_SOURCE_DIR}/src/compose.cc
  ${skiff_compose_partitions}
)


add_library(${PROJECT_NAME} STATIC ${skiff_sources})
add_library(skiff::skiff ALIAS ${PROJECT_NAME})
# The stand-in for Skia draws through the browser's 2D context under
# Emscripten, nowhere elsewhere.
if(NOT SKIFF_SKIA)
  if(SKIFF_EMSCRIPTEN)
    target_sources(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/skia_lite_page.cc)
  else()
    target_sources(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/skia_lite_none.cc)
  endif()
endif()
# In this build only, as Skia and Boost.PFR: an installed copy finds splice
# again, in its config.
target_link_libraries(${PROJECT_NAME} PUBLIC $<BUILD_INTERFACE:splice>)
target_link_libraries(${PROJECT_NAME} PUBLIC skiff_core)
option(SKIFF_RUNTIME_MODEL "Outside a release build, edit and look at a model through its runtime layer" ON)
target_compile_definitions(skiff_model PUBLIC
  $<$<AND:$<BOOL:${SKIFF_ERASE_WALKS}>,$<BOOL:${SKIFF_RUNTIME_MODEL}>,$<NOT:$<CONFIG:Release>>>:SKIFF_RUNTIME_MODEL>)
option(SKIFF_SHARE_DEBUG_ALGORITHMS "In Debug, share layout and drawing code between erased node types" ON)
target_compile_definitions(${PROJECT_NAME} PUBLIC
  $<$<AND:$<BOOL:${SKIFF_ERASE_WALKS}>,$<BOOL:${SKIFF_SHARE_DEBUG_ALGORITHMS}>,$<CONFIG:Debug>>:SKIFF_SHARED_DEBUG_ALGORITHMS>)
# skiff's own code optimised in a Debug build -- still with its debug
# information, its checks and its erased walks; the program's own code as
# the program builds it. What a Debug program spends laying out, drawing and
# walking is skiff's code (made once in skiff, SKIFF_SHARED_DEBUG_ALGORITHMS):
# unoptimised, a page of a chat's history took milliseconds to lay out.
option(SKIFF_OPTIMIZE_DEBUG "In a Debug build, compile skiff itself optimised (-O2, with -g)" OFF)
if(SKIFF_OPTIMIZE_DEBUG)
  foreach(optimised skiff_model skiff_core ${PROJECT_NAME})
    target_compile_options(${optimised} PRIVATE $<$<CONFIG:Debug>:-O2>)
  endforeach()
endif()

# PUBLIC: anything linking this gets `import skia`, `import skiff.paint`,
# `import skiff.scene` and `import skiff.nodes`.
target_sources(${PROJECT_NAME} PUBLIC
  FILE_SET CXX_MODULES FILES ${skiff_sources})

set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD ${skiff_cxx_standard})
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_${skiff_cxx_standard})
if(skiff_cxx_standard LESS 26)
  # In this build only, as Skia below: Boost.PFR built here as a module is a
  # target of this build directory, and install(EXPORT) refuses one that
  # needs it. An installed copy finds Boost's pfr again, in its config.
  target_link_libraries(${PROJECT_NAME} PUBLIC $<BUILD_INTERFACE:Boost::pfr>)
endif()
if(SKIFF_TEXT_SHAPING)
  target_compile_definitions(${PROJECT_NAME} PUBLIC SKIFF_TEXT_SHAPING)
  target_link_libraries(${PROJECT_NAME} PUBLIC alef::alef ${skiff_harfbuzz_target})
endif()

# Skia as a target rather than as flags and paths. What its headers are cut
# by -- SK_GANESH, SK_GRAPHITE, SK_VULKAN, which codecs are compiled in --
# comes with it, and skia.cc is written against exactly those.
#
# In this build only. A Skia the provider built is a target of this build
# directory, and install(EXPORT) refuses to export something that links it
# -- rightly, since what would be installed is a library whose dependency
# exists nowhere else. So an installed copy names Skia the way a machine can
# answer for it, which is what the config file below writes.
if(SKIFF_SKIA)
target_link_libraries(${PROJECT_NAME} PUBLIC $<BUILD_INTERFACE:Skia::skia>)
endif()
if(NOT SKIFF_SKIA)
  # Nothing of Skia's, and nothing that draws with GL.
elseif(ANDROID AND SKIFF_EGL_LIBRARY AND SKIFF_GLES_LIBRARY)
  target_link_libraries(${PROJECT_NAME} PUBLIC
    ${SKIFF_EGL_LIBRARY} ${SKIFF_GLES_LIBRARY})
elseif(NOT SKIFF_EMSCRIPTEN AND TARGET OpenGL::GL)
  target_link_libraries(${PROJECT_NAME} PUBLIC OpenGL::GL)
endif()

endif()
set(skiff_targets skiff::core skiff::model)
set(skiff_built skiff_core skiff_model)
if(SKIFF_UI)
  list(PREPEND skiff_targets skiff::skiff)
  list(PREPEND skiff_built ${PROJECT_NAME})
endif()

# skiff.web: the HTML backend -- a tree that is a page, its nodes the
# document's elements laid out by the browser, bound to a model through
# skiff.bind as the scene's are. Nothing of Skia in it. Under Emscripten the
# elements are the document's; elsewhere they are a tree kept in memory,
# which a test reads back as HTML and sends events into.
option(SKIFF_WEB "Build skiff.web, the HTML backend" ON)
if(SKIFF_WEB)
  add_library(skiff_web STATIC)
  add_library(skiff::web ALIAS skiff_web)
  set_target_properties(skiff_web PROPERTIES
    EXPORT_NAME web CXX_STANDARD ${skiff_cxx_standard})
  target_compile_features(skiff_web PUBLIC cxx_std_${skiff_cxx_standard})
  target_sources(skiff_web PUBLIC
    FILE_SET CXX_MODULES FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/web.cc
                               ${CMAKE_CURRENT_SOURCE_DIR}/src/web/css.cc
                               ${CMAKE_CURRENT_SOURCE_DIR}/src/web/dom.cc
                               ${CMAKE_CURRENT_SOURCE_DIR}/src/web/memory.cc
                               # Declarations only, in every build, so that
                               # skiff.web can export it: what defines them
                               # (dom_blitz.cc, the engine) comes with
                               # SKIFF_WEB_DOM=blitz, and only a host that
                               # shows the page there calls them.
                               ${CMAKE_CURRENT_SOURCE_DIR}/src/web/blitz.cc)
  # The document the dom writes to: the browser's (Emscripten); Blitz's, an
  # engine embedded and called directly (SKIFF_WEB_DOM=blitz: skiff-blitz,
  # Rust, built here with cargo); else the tree kept in memory.
  set(SKIFF_WEB_DOM "memory" CACHE STRING "skiff.web's document outside a browser: memory, or blitz")
  if(SKIFF_EMSCRIPTEN)
    target_sources(skiff_web PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/web/dom_em.cc)
  elseif(SKIFF_WEB_DOM STREQUAL "blitz")
    # skiff-blitz, the Rust crate here (src/web/blitz), built through
    # cmake-everywhere's cargo import as a port of a source in this tree:
    # its rustc invocations in this build's graph, its C and C++ compiled by
    # this build's compilers, and what it needs to link asked of rustc. Its
    # Cargo.lock pins what is built.
    if(NOT COMMAND cme_declare_port)
      message(FATAL_ERROR "skiff: SKIFF_WEB_DOM=blitz builds skiff-blitz through cmake-everywhere's cargo import")
    endif()
    cme_declare_port(
      NAME skiff-blitz
      PROVIDES skiff-blitz skiff_blitz
      VERSION 0.1.0
      IMPORT cargo
      SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/web/blitz"
      LICENSE AGPL-3.0-only
      TARGETS skiff::blitz-engine
    )
    find_package(skiff-blitz REQUIRED)
    target_sources(skiff_web PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/web/dom_blitz.cc)
    target_link_libraries(skiff_web PUBLIC $<BUILD_INTERFACE:skiff::blitz-engine>)
  else()
    target_sources(skiff_web PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/web/dom_fake.cc)
  endif()
  target_link_libraries(skiff_web PUBLIC skiff_core)
  list(PREPEND skiff_targets skiff::web)
  list(PREPEND skiff_built skiff_web)
endif()

# skiff.mirror: a scene's tree as the elements of skiff.web's document, laid
# out and painted by whatever is behind it -- a browser, an engine embedded
# and called directly, or the in-memory document of the tests.
if(SKIFF_WEB AND SKIFF_UI)
  add_library(skiff_mirror STATIC)
  add_library(skiff::mirror ALIAS skiff_mirror)
  set_target_properties(skiff_mirror PROPERTIES
    EXPORT_NAME mirror CXX_STANDARD ${skiff_cxx_standard})
  target_compile_features(skiff_mirror PUBLIC cxx_std_${skiff_cxx_standard})
  target_sources(skiff_mirror PUBLIC
    FILE_SET CXX_MODULES FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/mirror.cc)
  target_link_libraries(skiff_mirror PUBLIC ${PROJECT_NAME} skiff_web)
  list(PREPEND skiff_targets skiff::mirror)
  list(PREPEND skiff_built skiff_mirror)
endif()

# skiff.wire: internal retained-mode binary UI protocol over bolt between
# Skia-less AGPL-3.0-only skiff clients and a skiffd Skia host.
if(SKIFF_WIRE AND SKIFF_UI)
  if(NOT TARGET bolt::bolt)
    if(COMMAND cme_declare_port)
      cme_declare_port(NAME bolt PROVIDES bolt
        GITHUB_REPOSITORY j4niwzis/bolt
        GIT_TAG main
        VERSION 0.1.0
        LICENSE AGPL-3.0-only
        TARGETS bolt::bolt)
      cme_options(bolt "BOLT_TESTS OFF" "BOLT_BENCH OFF" "BOLT_INSTALL OFF")
      cme_find_package(bolt REQUIRED)
    else()
      find_package(bolt REQUIRED)
    endif()
  endif()
  add_library(skiff_wire STATIC)
  add_library(skiff::wire ALIAS skiff_wire)
  set_target_properties(skiff_wire PROPERTIES
    EXPORT_NAME wire CXX_STANDARD ${skiff_cxx_standard})
  target_compile_features(skiff_wire PUBLIC cxx_std_${skiff_cxx_standard})
  target_sources(skiff_wire
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src/wire/proto_codec.cc
    PUBLIC FILE_SET CXX_MODULES FILES
      ${CMAKE_CURRENT_SOURCE_DIR}/src/wire/proto.cc
      ${CMAKE_CURRENT_SOURCE_DIR}/src/wire/transport.cc
      ${CMAKE_CURRENT_SOURCE_DIR}/src/wire/client.cc
      ${CMAKE_CURRENT_SOURCE_DIR}/src/wire/host.cc
      ${CMAKE_CURRENT_SOURCE_DIR}/src/wire.cc)
  target_link_libraries(skiff_wire PUBLIC ${PROJECT_NAME} bolt::bolt)
  list(PREPEND skiff_targets skiff::wire)
  list(PREPEND skiff_built skiff_wire)
endif()

# ---- What this library is, said by the library ----
#
# A consumer writes find_package(skiff) and this says the rest: where it
# comes from, what it needs, and what it produces. The declaration is
# installed beside the library, under share/cmake-everywhere/ports, so a
# prefix that has skiff has the description of skiff -- which is what lets a
# machine answer for it instead of everyone fetching it again.
if(COMMAND cme_declare_port)
  cme_declare_port(
    NAME skiff
    PROVIDES skiff
    VERSION ${PROJECT_VERSION}
    GITHUB_REPOSITORY j4niwzis/skiff
    GIT_TAG main
    LICENSE AGPL-3.0-only
    # Skia with its font stack, said again where a consumer of skiff will
    # read it. The codecs and the backend are the features' own, above: a
    # description saying png and jpeg here had Skia taken for those alone,
    # before skiff was asked for gif.
    #
    # No backend named: this library draws through the canvas and makes no
    # context of its own, so which backend there is -- Ganesh on GL, Graphite
    # on Vulkan, or none at all -- is decided by the program that draws.
    DEPENDS "skia[freetype]"
    TARGETS ${skiff_targets}
    CHECK_HEADER skiff/skiff.modules
  )
endif()

# ---- Installing it ----
#
# The module interface units go with it: a consumer of a C++20 module library
# compiles its own binary module interface from the source, so an installed
# library that keeps its sources to itself cannot be consumed at all.
# Installing is what a build of this library does; a build that embeds it
# does not.
#
# Inside another build its dependencies are that build's targets -- Skia
# comes from a port, as skia_skia -- and exporting a target that links one of
# those is an error: "requires target skia_skia that is not in any export
# set". Which is right. What would be installed there is a library whose
# dependencies exist only in the build directory it came from.
option(SKIFF_INSTALL "Install skiff and its CMake package"
       ${PROJECT_IS_TOP_LEVEL})
if(SKIFF_INSTALL AND SKIFF_UI AND NOT SKIFF_SKIA)
  message(STATUS "skiff: the stand-in for Skia is for tests; nothing is installed")
  set(SKIFF_INSTALL OFF)
endif()
if(SKIFF_INSTALL)
  include(GNUInstallDirs)
  install(TARGETS ${skiff_built}
    EXPORT skiffTargets
    FILE_SET CXX_MODULES DESTINATION ${CMAKE_INSTALL_LIBDIR}/skiff/modules
    FILE_SET HEADERS DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
  install(EXPORT skiffTargets
    NAMESPACE skiff::
    CXX_MODULES_DIRECTORY modules
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/skiff)
  # Everything the exported targets name has to be found again by whoever
  # includes this, in the same words -- and whoever includes this may have no
  # provider at all, which is the case this file is written for: a consumer
  # with nothing but a prefix. So Skia is asked for the way a machine can
  # answer without one, through pkg-config, and a consumer that does have a
  # provider has that call answered by it instead. OpenGL arrives as a
  # target, and a target is a name that means nothing in another build until
  # something makes it -- "links to OpenGL::GL but the target was not
  # found", which is where a consumer of this stopped.
  set(skiff_config "include(CMakeFindDependencyMacro)\n")
  # Skia by its CMake package where there is one -- a provider's answer, or
  # a prefix's SkiaConfig.cmake -- with the components this was built with;
  # by pkg-config (skia.pc) where there is none. A Skia installed with a
  # package and no skia.pc stopped a consumer at pkg_check_modules.
  if(SKIFF_UI)
  set(skiff_skia_asked ${skiff_skia_components} ${SKIFF_SKIA_COMPONENTS})
  list(JOIN skiff_skia_asked " " skiff_skia_listed)
  string(APPEND skiff_config
    "find_package(Skia QUIET COMPONENTS ${skiff_skia_listed})\n"
    "if(NOT TARGET Skia::skia)\n"
    "  find_dependency(PkgConfig)\n"
    "  pkg_check_modules(SKIA REQUIRED skia)\n"
    "endif()\n")
  endif()
  # OpenGL where this linked it, and only there: a machine whose GL is not
  # one FindOpenGL knows (OpenGL ES, a GL of its own) has no OpenGL::GL, and
  # nothing of skiff's named it.
  if(SKIFF_UI AND NOT ANDROID AND NOT SKIFF_EMSCRIPTEN AND TARGET OpenGL::GL)
    string(APPEND skiff_config "find_dependency(OpenGL)\n")
  endif()
  # And with text shaping, what the targets link besides: alef, at the
  # commit this was built against, and HarfBuzz the way this found it.
  # Not said, a consumer met "links to alef::alef but the target was not
  # found".
  if(SKIFF_TEXT_SHAPING)
  string(APPEND skiff_config
    "if(COMMAND cme_find_package)\n"
    "  cme_declare_port(NAME alef PROVIDES alef\n"
    "    GITHUB_REPOSITORY j4niwzis/alef\n"
    "    GIT_TAG ${skiff_alef_tag}\n"
    "    LICENSE AGPL-3.0-only\n"
    "    TARGETS alef)\n"
    "  cme_options(alef \"ALEF_TESTS OFF\")\n"
    "  cme_find_package(alef COMPONENTS grapheme line bidi REQUIRED)\n"
    "else()\n"
    "  find_dependency(alef)\n"
    "endif()\n")
  if(skiff_harfbuzz_target STREQUAL "PkgConfig::skiff_harfbuzz")
    string(APPEND skiff_config
      "if(NOT TARGET PkgConfig::skiff_harfbuzz)\n"
      "  find_dependency(PkgConfig)\n"
      "  pkg_check_modules(skiff_harfbuzz REQUIRED IMPORTED_TARGET GLOBAL harfbuzz)\n"
      "endif()\n")
  else()
    string(APPEND skiff_config
      "if(NOT TARGET harfbuzz::harfbuzz)\n"
      "  if(COMMAND cme_find_package)\n"
      "    cme_find_package(harfbuzz REQUIRED)\n"
      "  else()\n"
      "    find_dependency(harfbuzz)\n"
      "  endif()\n"
      "endif()\n")
  endif()
  endif()
  # What its module interfaces import and this build made in-tree, found
  # again: splice, and -- built on C++23, its aggregates walked by
  # Boost.PFR -- Boost.PFR as a module. Where cmake-everywhere answers, as
  # this build was answered: splice's port declared as here, and Boost's
  # pfr[modules], which a machine's Boost does not ship, built from its
  # sources, downloaded. Else what the machine has. Never found, a consumer
  # compiling the installed interfaces stopped at "module 'splice' not
  # found" (and, on C++23, at find_dependency(Boost COMPONENTS pfr)).
  string(APPEND skiff_config "if(COMMAND cme_find_package)\n")
  if(SKIFF_UI)
  string(APPEND skiff_config
    "  cme_declare_port(NAME splice PROVIDES splice\n"
    "    GITHUB_REPOSITORY j4niwzis/splice\n"
    "    GIT_TAG ${skiff_splice_tag}\n"
    "    LICENSE GPL-3.0-only\n"
    "    TARGETS splice)\n"
    "  cme_options(splice \"SPLICE_TESTS OFF\")\n"
    "  cme_find_package(splice REQUIRED)\n")
  if(SKIFF_WIRE)
    string(APPEND skiff_config
      "  if(NOT TARGET bolt::bolt)\n"
      "    cme_declare_port(NAME bolt PROVIDES bolt\n"
      "      GITHUB_REPOSITORY j4niwzis/bolt\n"
      "      GIT_TAG main\n"
      "      VERSION 0.1.0\n"
      "      LICENSE AGPL-3.0-only\n"
      "      TARGETS bolt::bolt)\n"
      "    cme_options(bolt \"BOLT_TESTS OFF\" \"BOLT_BENCH OFF\" \"BOLT_INSTALL OFF\")\n"
      "    cme_find_package(bolt REQUIRED)\n"
      "  endif()\n")
  endif()
  endif()
  if(skiff_cxx_standard LESS 26)
    # As this build did: the module of Boost.PFR imports std, and CMake
    # gives a target the std module only at C++23 -- its own target asks
    # for C++20, so the standard is said before it is made. Left unsaid, a
    # consumer of the installed skiff built it at C++20 and stopped at
    # "module 'std' not found".
    string(APPEND skiff_config
      "  if(NOT DEFINED CMAKE_CXX_STANDARD)\n"
      "    set(CMAKE_CXX_STANDARD 23)\n"
      "  endif()\n"
      "  cme_find_package(Boost COMPONENTS pfr[modules] REQUIRED)\n")
  endif()
  string(APPEND skiff_config "else()\n")
  if(SKIFF_UI)
    string(APPEND skiff_config "  find_dependency(splice)\n")
    if(SKIFF_WIRE)
      string(APPEND skiff_config "  find_dependency(bolt)\n")
    endif()
  endif()
  if(skiff_cxx_standard LESS 26)
    string(APPEND skiff_config "  find_dependency(Boost COMPONENTS pfr)\n")
  endif()
  string(APPEND skiff_config "endif()\n")
  string(APPEND skiff_config
    "include(\"\${CMAKE_CURRENT_LIST_DIR}/skiffTargets.cmake\")\n")
  if(SKIFF_UI)
  # And Skia put back on the target, since the exported one carries it only
  # in the build interface. A consumer of this compiles the module interface
  # units that are installed beside it, so it needs Skia's headers, the
  # defines they are cut by, and the library itself -- the first two say
  # which declarations in those headers are real, and getting them wrong is
  # a module that compiles against a different Skia than this was built for.
  get_target_property(skiff_skia_defines Skia::skia INTERFACE_COMPILE_DEFINITIONS)
  if(skiff_skia_defines)
    list(JOIN skiff_skia_defines " " skiff_skia_defines)
    string(APPEND skiff_config
      "set_property(TARGET skiff::skiff APPEND PROPERTY\n"
      "             INTERFACE_COMPILE_DEFINITIONS ${skiff_skia_defines})\n")
  endif()
  # Skia's package's target where it was found so, as the module
  # interfaces' too; pkg-config's paths and libraries else.
  string(APPEND skiff_config
    "if(TARGET Skia::skia)\n"
    "  set_property(TARGET skiff::skiff APPEND PROPERTY INTERFACE_LINK_LIBRARIES Skia::skia)\n"
    "  set_property(TARGET skiff::skiff APPEND PROPERTY IMPORTED_CXX_MODULES_LINK_LIBRARIES Skia::skia)\n"
    "else()\n"
    "  set_property(TARGET skiff::skiff APPEND PROPERTY\n"
    "               INTERFACE_INCLUDE_DIRECTORIES \${SKIA_INCLUDE_DIRS})\n"
    "  set_property(TARGET skiff::skiff APPEND PROPERTY\n"
    "               INTERFACE_LINK_LIBRARIES \${SKIA_LDFLAGS} \${SKIA_LIBRARIES})\n"
    "endif()\n")
  # Twice each: the installed interfaces are compiled by the consumer as a
  # target of their own, and that target takes what it imports from
  # IMPORTED_CXX_MODULES_LINK_LIBRARIES, not from the link interface. Named
  # only in the second, splice was built and linked and its module was still
  # missing from the module map the interfaces were compiled with.
  # On every installed target whose interfaces import it, not on skiff::skiff
  # alone: each is compiled by the consumer as a target of its own, and
  # skiff::core's imported splice -- as skiff::model's, below, Boost.PFR --
  # with nothing saying where it was.
  string(APPEND skiff_config
    "foreach(skiff_target IN ITEMS skiff::core skiff::skiff skiff::wire)\n"
    "  if(TARGET \${skiff_target})\n"
    "    set_property(TARGET \${skiff_target} APPEND PROPERTY INTERFACE_LINK_LIBRARIES splice)\n"
    "    set_property(TARGET \${skiff_target} APPEND PROPERTY IMPORTED_CXX_MODULES_LINK_LIBRARIES splice)\n"
    "  endif()\n"
    "endforeach()\n")
  if(SKIFF_WIRE)
    string(APPEND skiff_config
      "if(TARGET skiff::wire AND TARGET bolt::bolt)\n"
      "  set_property(TARGET skiff::wire APPEND PROPERTY INTERFACE_LINK_LIBRARIES bolt::bolt)\n"
      "  set_property(TARGET skiff::wire APPEND PROPERTY IMPORTED_CXX_MODULES_LINK_LIBRARIES bolt::bolt)\n"
      "endif()\n")
  endif()
  endif()
  # Boost.PFR, on C++23, where skiff.aggregate is: skiff::model and every
  # target over it. Said only of skiff::skiff, a consumer compiling the
  # installed skiff::model stopped at "module 'boost.pfr' not found".
  if(skiff_cxx_standard LESS 26)
    string(APPEND skiff_config
      "foreach(skiff_target IN ITEMS skiff::model skiff::core skiff::skiff)\n"
      "  if(TARGET \${skiff_target})\n"
      "    set_property(TARGET \${skiff_target} APPEND PROPERTY INTERFACE_LINK_LIBRARIES Boost::pfr)\n"
      "    set_property(TARGET \${skiff_target} APPEND PROPERTY IMPORTED_CXX_MODULES_LINK_LIBRARIES Boost::pfr)\n"
      "  endif()\n"
      "endforeach()\n")
  endif()
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/skiffConfig.cmake" "${skiff_config}")
  # And which version it is: find_package(skiff 0.1.0) -- skiff-widgets'
  # -- passes over a config file that does not say, as one of no version.
  include(CMakePackageConfigHelpers)
  write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/skiffConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/skiffConfig.cmake"
                "${CMAKE_CURRENT_BINARY_DIR}/skiffConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/skiff)
endif()
