# Generate shader headers for the engine together with a game's extra passes.
# GLSLANG is glslangValidator. For WGSL the host supplies a Tint driver target named wgsl.
function(strategikon_shaders backend game_dir)
  set(ENGINE_SHADERS ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../shaders)
  file(GLOB SHARED CONFIGURE_DEPENDS ${game_dir}/*.glsl ${ENGINE_SHADERS}/*.glsl)
  file(GLOB SHADERS CONFIGURE_DEPENDS ${game_dir}/*.vert ${game_dir}/*.frag ${game_dir}/*.comp ${ENGINE_SHADERS}/*.vert ${ENGINE_SHADERS}/*.frag ${ENGINE_SHADERS}/*.comp)
  if(backend STREQUAL "vulkan")
    set(SPV ${CMAKE_BINARY_DIR}/spv)
    file(MAKE_DIRECTORY ${SPV})
    foreach(s ${SHADERS})
      get_filename_component(file ${s} NAME)
      string(REPLACE "." "_" n ${file})
      add_custom_command(OUTPUT ${SPV}/${n}.h
        COMMAND ${GLSLANG} -V --target-env vulkan1.3 -I${game_dir} -I${ENGINE_SHADERS} --vn ${n} -o ${SPV}/${n}.h ${s}
        DEPENDS ${s} ${SHARED} VERBATIM)
      list(APPEND SPV_H ${SPV}/${n}.h)
    endforeach()

    foreach(s terrain terrain_dug things)          # the same vertices, seen from the sun
      add_custom_command(OUTPUT ${SPV}/${s}_shadow.h
        COMMAND ${GLSLANG} -V --target-env vulkan1.3 -DSHADOW -I${game_dir} -I${ENGINE_SHADERS} --vn ${s}_shadow -o ${SPV}/${s}_shadow.h ${ENGINE_SHADERS}/${s}.vert
        DEPENDS ${ENGINE_SHADERS}/${s}.vert ${SHARED} VERBATIM)
      list(APPEND SPV_H ${SPV}/${s}_shadow.h)
    endforeach()

    set(SPV ${SPV} PARENT_SCOPE)
    set(SPV_H ${SPV_H} PARENT_SCOPE)
  elseif(backend STREQUAL "webgpu")
    set(WGSL ${CMAKE_BINARY_DIR}/wgsl_h)
    find_program(SPIRV_OPT spirv-opt)
    file(MAKE_DIRECTORY ${WGSL})
    function(to_wgsl name file)                   # GLSL to SPIR-V as above but with WEB, then Tint
      if(file MATCHES "\\.vert$")
        list(APPEND ARGN -DVERTEX)
      endif()
      # A browser compiles them anew at every visit, and the land's are long: Firefox on Windows took half as long again for them as they stand in the source.
      set(SHORTER)
      if(SPIRV_OPT)
        set(SHORTER COMMAND ${SPIRV_OPT} --preserve-interface --preserve-bindings -O ${WGSL}/${name}.spv -o ${WGSL}/${name}.spv)
      endif()
      add_custom_command(OUTPUT ${WGSL}/${name}.h
        COMMAND ${GLSLANG} -V --quiet --target-env vulkan1.1 -DWEB ${ARGN} -I${game_dir} -I${ENGINE_SHADERS} -o ${WGSL}/${name}.spv ${file}
        ${SHORTER}
        COMMAND wgsl ${WGSL}/${name}.spv ${WGSL}/${name}.h ${name} ${WGSL}/${name}.wgsl
        DEPENDS ${file} ${SHARED} wgsl VERBATIM)
    endfunction()
    foreach(s ${SHADERS})
      get_filename_component(file ${s} NAME)
      string(REPLACE "." "_" n ${file})
      to_wgsl(${n} ${s})
      list(APPEND WGSL_H ${WGSL}/${n}.h)
    endforeach()
    foreach(s terrain terrain_dug things)
      to_wgsl(${s}_shadow ${ENGINE_SHADERS}/${s}.vert -DSHADOW)
      list(APPEND WGSL_H ${WGSL}/${s}_shadow.h)
    endforeach()
    set(WGSL ${WGSL} PARENT_SCOPE)
    set(WGSL_H ${WGSL_H} PARENT_SCOPE)
  else()
    message(FATAL_ERROR "Unsupported graphics backend: ${backend}")
  endif()
endfunction()

function(strategikon_renderer target backend)
  if(NOT backend MATCHES "^(vulkan|webgpu)$")
    message(FATAL_ERROR "Unsupported graphics backend: ${backend}")
  endif()
  set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/render")
  file(GLOB renderer CONFIGURE_DEPENDS "${root}/*.cpp" "${root}/${backend}/*.cpp")
  target_sources(${target} PRIVATE ${renderer})
  target_link_libraries(${target} PRIVATE Strategikon::Strategikon)
  set_source_files_properties(${root}/vulkan/vma.cpp ${root}/png.cpp PROPERTIES COMPILE_OPTIONS -w)
endfunction()

function(strategikon_browser_files target)
  target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/web/source.cpp")
endfunction()
