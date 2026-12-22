# libvisio and the parts of librevenge it needs, built from 3rdparty/ as one static
# library (netd_libvisio). Used where no system libvisio is found (Windows, macOS,
# and the CI builds of every platform).
# Needs: Boost headers (spirit, phoenix, algorithm, lexical_cast, archive iterators),
# libxml2 and zlib. ICU is not needed: 3rdparty/icu-shim converts old Visio text
# with iconv or the Windows code page functions.
set(_rv ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/librevenge)
set(_lv ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/libvisio)

find_package(Boost QUIET)
find_package(LibXml2 QUIET)
find_package(ZLIB QUIET)
if(NOT WIN32)
    find_package(Iconv QUIET)
endif()

if(NOT Boost_FOUND OR NOT LibXml2_FOUND OR NOT ZLIB_FOUND OR (NOT WIN32 AND NOT Iconv_FOUND))
    message(STATUS "libvisio (bundled): missing Boost headers, libxml2, zlib or iconv - .vsd support off")
    return()
endif()

# Static library: its dependencies must be visible to whoever links NetDraft's libraries.
foreach(_t Boost::headers LibXml2::LibXml2 ZLIB::ZLIB Iconv::Iconv)
    if(TARGET ${_t})
        get_target_property(_imported ${_t} IMPORTED)
        get_target_property(_global ${_t} IMPORTED_GLOBAL)
        if(_imported AND NOT _global)
            set_target_properties(${_t} PROPERTIES IMPORTED_GLOBAL TRUE)
        endif()
    endif()
endforeach()

file(GLOB _lv_sources ${_lv}/src/*.cpp)
add_library(netd_libvisio STATIC
    ${_rv}/src/RVNGBinaryData.cpp ${_rv}/src/RVNGProperty.cpp ${_rv}/src/RVNGPropertyList.cpp
    ${_rv}/src/RVNGPropertyListVector.cpp ${_rv}/src/RVNGString.cpp ${_rv}/src/RVNGStringVector.cpp
    ${_rv}/src/RVNGMemoryStream.cpp ${_rv}/src/RVNGOLEStream.cpp ${_rv}/src/RVNGStreamImplementation.cpp
    ${_rv}/src/RVNGZipStream.cpp ${_rv}/src/RVNGSVGDrawingGenerator.cpp
    ${_lv_sources})
set_target_properties(netd_libvisio PROPERTIES CXX_STANDARD 17 POSITION_INDEPENDENT_CODE ON AUTOMOC OFF)
target_include_directories(netd_libvisio
    PUBLIC ${_rv}/inc ${_lv}/inc
    PRIVATE ${_rv}/src ${_lv}/src ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/icu-shim)
target_compile_definitions(netd_libvisio PRIVATE LIBREVENGE_BUILD LIBVISIO_BUILD BOOST_ALL_NO_LIB
                                                 $<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN>)
target_link_libraries(netd_libvisio PRIVATE Boost::headers LibXml2::LibXml2 ZLIB::ZLIB)
if(NOT WIN32)
    target_link_libraries(netd_libvisio PRIVATE Iconv::Iconv)
endif()
if(MSVC)
    target_compile_options(netd_libvisio PRIVATE /w /bigobj /utf-8)
else()
    target_compile_options(netd_libvisio PRIVATE -w)
endif()
message(STATUS "libvisio: bundled (3rdparty/libvisio 0.1.8, librevenge 0.0.7)")
