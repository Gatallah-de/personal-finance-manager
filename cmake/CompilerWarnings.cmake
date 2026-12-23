# Warning flags for this project's own targets (dependencies are built with their defaults).

function(finance_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
        if(FINANCE_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic
            -Wshadow -Wconversion -Wsign-conversion
            -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual
            -Wimplicit-fallthrough
            # GCC reports false positives inside libstdc++ when optimising (seen with GCC 15
            # in <streambuf>), so this one is only enabled for unoptimised builds.
            $<$<CONFIG:Debug>:-Wnull-dereference>)
        if(FINANCE_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

option(FINANCE_PORTABLE "Linux/GCC: link libstdc++ and libgcc statically (release binaries)"
       OFF)

# Executables: warnings, plus a fully static runtime on MinGW so the binary does not
# crash when another, incompatible libstdc++ DLL (e.g. Git for Windows') is first on PATH.
# With FINANCE_PORTABLE, Linux binaries depend only on glibc.
function(finance_configure_executable target)
    finance_set_warnings(${target})
    if(MINGW)
        target_link_options(${target} PRIVATE -static)
    elseif(FINANCE_PORTABLE AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
    endif()
endfunction()
