# Licensed to the Apache Software Foundation (ASF) under one
# or more contributor license agreements.  See the NOTICE file
# distributed with this work for additional information
# regarding copyright ownership.  The ASF licenses this file
# to you under the Apache License, Version 2.0 (the
# "License"); you may not use this file except in compliance
# with the License.  You may obtain a copy of the License at
#
#   http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing,
# software distributed under the License is distributed on an
# "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
# KIND, either express or implied.  See the License for the
# specific language governing permissions and limitations
# under the License.

if(WIN32)
  if(MSVC_VERSION GREATER_EQUAL 1900)
    set(ODBCINST legacy_stdio_definitions odbccp32 shlwapi)
  elseif(MINGW)
    set(ODBCINST odbccp32 shlwapi)
  endif()
elseif(APPLE)
  set(ODBCINST iodbc iodbcinst)
  # A bare `iodbc` can resolve to a different iODBC than ODBC_LIBRARY, such as the
  # SDK stub for the system iODBC in /usr/lib. Take both libraries from the
  # directory of ODBC_LIBRARY when they are there, so that only one driver manager
  # is linked.
  # For a framework, ODBC_LIBRARY is the bundle path, such as
  # /Library/Frameworks/iODBC.framework. Its "directory" is /Library/Frameworks,
  # which holds many frameworks and no libiodbc.dylib.
  if(ODBC_LIBRARY AND NOT ODBC_LIBRARY MATCHES "\\.framework$")
    get_filename_component(ARROW_ODBC_LIBRARY_DIR "${ODBC_LIBRARY}" DIRECTORY)
    find_library(ARROW_IODBC_LIBRARY
                 NAMES iodbc
                 PATHS "${ARROW_ODBC_LIBRARY_DIR}"
                 NO_DEFAULT_PATH)
    find_library(ARROW_IODBCINST_LIBRARY
                 NAMES iodbcinst
                 PATHS "${ARROW_ODBC_LIBRARY_DIR}"
                 NO_DEFAULT_PATH)
    if(ARROW_IODBC_LIBRARY AND ARROW_IODBCINST_LIBRARY)
      set(ODBCINST ${ARROW_IODBC_LIBRARY} ${ARROW_IODBCINST_LIBRARY})
    endif()
  endif()
else()
  set(ODBCINST odbcinst)
endif()

add_subdirectory(odbc_impl)
if(ARROW_BUILD_TESTS)
  add_subdirectory(tests)
endif()

arrow_install_all_headers("arrow/flight/sql/odbc")

# ODBC Release information
# Flight SQL ODBC version uses Arrow version
set(ODBC_PACKAGE_VERSION_MAJOR "${arrow_VERSION_MAJOR}")
set(ODBC_PACKAGE_VERSION_MINOR "${arrow_VERSION_MINOR}")
set(ODBC_PACKAGE_VERSION_PATCH "${arrow_VERSION_PATCH}")
set(ODBC_PACKAGE_NAME "Apache Arrow Flight SQL ODBC")
set(ODBC_PACKAGE_VENDOR "Dremio Corporation")

set(ARROW_FLIGHT_SQL_ODBC_SRCS entry_points.cc odbc_api.cc)

if(WIN32)
  set(VER_FILEVERSION
      "${ODBC_PACKAGE_VERSION_MAJOR},${ODBC_PACKAGE_VERSION_MINOR},${ODBC_PACKAGE_VERSION_PATCH},0"
  )
  set(VER_FILEVERSION_STR
      ${ODBC_PACKAGE_VERSION_MAJOR}.${ODBC_PACKAGE_VERSION_MINOR}.${ODBC_PACKAGE_VERSION_PATCH}
  )
  set(VER_COMPANYNAME_STR ${ODBC_PACKAGE_VENDOR})
  set(VER_PRODUCTNAME_STR ${ODBC_PACKAGE_NAME})

  configure_file("install/windows/versioninfo.rc.in" "install/versioninfo.rc" @ONLY)

  list(APPEND ARROW_FLIGHT_SQL_ODBC_SRCS odbc.def install/versioninfo.rc)
endif()

# Initialize install interface libs (only set on Windows and Linux)
set(ARROW_FLIGHT_SQL_ODBC_SHARED_INSTALL_INTERFACE_LIBS "")
set(ARROW_FLIGHT_SQL_ODBC_STATIC_INSTALL_INTERFACE_LIBS "")
set(ARROW_FLIGHT_SQL_ODBC_SHARED_PRIVATE_LINK_LIBS "")

# On macOS, always link Arrow libraries statically.
# On Windows and Linux, link Arrow libraries dynamically if the shared libraries are
# built, and statically otherwise.
if(APPLE)
  # macOS: arrow_odbc_spi_impl always links Arrow statically.
  # ODBC libraries are linked through STATIC_LINK_LIBS.
  set(ARROW_FLIGHT_SQL_ODBC_SHARED_LINK_LIBS arrow_odbc_spi_impl)
  set(ARROW_FLIGHT_SQL_ODBC_STATIC_LINK_LIBS ODBC::ODBC ${ODBCINST})
else()
  if(ARROW_BUILD_SHARED)
    set(ARROW_FLIGHT_SQL_ODBC_SHARED_LINK_LIBS arrow_flight_sql_shared
                                               arrow_odbc_spi_impl)
    set(ARROW_FLIGHT_SQL_ODBC_STATIC_LINK_LIBS arrow_flight_sql_static)
    list(APPEND ARROW_FLIGHT_SQL_ODBC_SHARED_INSTALL_INTERFACE_LIBS
         ArrowFlight::arrow_flight_sql_shared)
    list(APPEND ARROW_FLIGHT_SQL_ODBC_STATIC_INSTALL_INTERFACE_LIBS
         ArrowFlight::arrow_flight_sql_static)
  else()
    # Static Arrow deps — self-contained ODBC library
    set(ARROW_FLIGHT_SQL_ODBC_SHARED_LINK_LIBS arrow_flight_sql_static
                                               arrow_odbc_spi_impl)
    set(ARROW_FLIGHT_SQL_ODBC_STATIC_LINK_LIBS arrow_flight_sql_static)
    list(APPEND ARROW_FLIGHT_SQL_ODBC_SHARED_INSTALL_INTERFACE_LIBS
         ArrowFlight::arrow_flight_sql_static)
    list(APPEND ARROW_FLIGHT_SQL_ODBC_STATIC_INSTALL_INTERFACE_LIBS
         ArrowFlight::arrow_flight_sql_static)
  endif()
  list(APPEND ARROW_FLIGHT_SQL_ODBC_SHARED_PRIVATE_LINK_LIBS ODBC::ODBC ${ODBCINST})
endif()

add_arrow_lib(arrow_flight_sql_odbc
              BUILD_SHARED
              ON
              CMAKE_PACKAGE_NAME
              ArrowFlightSqlOdbc
              PKG_CONFIG_NAME
              arrow-flight-sql-odbc
              OUTPUTS
              ARROW_FLIGHT_SQL_ODBC_LIBRARIES
              SOURCES
              ${ARROW_FLIGHT_SQL_ODBC_SRCS}
              DEFINITIONS
              UNICODE
              SHARED_LINK_FLAGS
              ${ARROW_VERSION_SCRIPT_FLAGS} # Defined in cpp/arrow/CMakeLists.txt
              SHARED_LINK_LIBS
              ${ARROW_FLIGHT_SQL_ODBC_SHARED_LINK_LIBS}
              SHARED_INSTALL_INTERFACE_LIBS
              ${ARROW_FLIGHT_SQL_ODBC_SHARED_INSTALL_INTERFACE_LIBS}
              STATIC_LINK_LIBS
              ${ARROW_FLIGHT_SQL_ODBC_STATIC_LINK_LIBS}
              STATIC_INSTALL_INTERFACE_LIBS
              ${ARROW_FLIGHT_SQL_ODBC_STATIC_INSTALL_INTERFACE_LIBS}
              SHARED_PRIVATE_LINK_LIBS
              ${ARROW_FLIGHT_SQL_ODBC_SHARED_PRIVATE_LINK_LIBS})

foreach(LIB_TARGET ${ARROW_FLIGHT_SQL_ODBC_LIBRARIES})
  target_compile_definitions(${LIB_TARGET} PRIVATE ARROW_FLIGHT_SQL_ODBC_EXPORTING)
endforeach()

if(NOT WIN32)
  if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
    set(ARROW_FLIGHT_SQL_ODBC_SO "${CMAKE_INSTALL_LIBDIR}")
  else()
    set(ARROW_FLIGHT_SQL_ODBC_SO "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}")
  endif()
  string(APPEND ARROW_FLIGHT_SQL_ODBC_SO
         "/$<TARGET_FILE_NAME:arrow_flight_sql_odbc_shared>")
  # Expand only @...@. $<...> aren't expanded.
  configure_file("arrow-flight-sql-odbc-template.ini.in"
                 "arrow-flight-sql-odbc-template.ini.generate.in" @ONLY)
  # Expand only $<...>.
  file(GENERATE
       OUTPUT "$<CONFIG>/arrow-flight-sql-odbc-template.ini"
       INPUT "${CMAKE_CURRENT_BINARY_DIR}/arrow-flight-sql-odbc-template.ini.generate.in")
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/arrow-flight-sql-odbc-template.ini"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}/flight/sql/odbc")
endif()

# Construct ODBC Windows installer. Only Release installer is supported
if(ARROW_FLIGHT_SQL_ODBC_INSTALLER)

  include(InstallRequiredSystemLibraries)

  set(CPACK_RESOURCE_FILE_LICENSE
      "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../LICENSE.txt")

  set(CPACK_PACKAGE_VERSION_MAJOR ${ODBC_PACKAGE_VERSION_MAJOR})
  set(CPACK_PACKAGE_VERSION_MINOR ${ODBC_PACKAGE_VERSION_MINOR})
  set(CPACK_PACKAGE_VERSION_PATCH ${ODBC_PACKAGE_VERSION_PATCH})

  set(CPACK_PACKAGE_NAME ${ODBC_PACKAGE_NAME})
  # Make sure the MSI name contains only hyphens, not spaces
  string(REPLACE " " "-" CPACK_PACKAGE_NAME "${CPACK_PACKAGE_NAME}")
  # Indicate that installers are built from Dremio
  set(CPACK_PACKAGE_VENDOR ${ODBC_PACKAGE_VENDOR})
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
      "Apache Arrow Flight SQL ODBC Driver (built from Dremio)")
  set(CPACK_PACKAGE_CONTACT "https://community.dremio.com/")

  if(WIN32)
    install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS}
            DESTINATION bin
            COMPONENT ArrowFlightSQLODBC)
    install(TARGETS arrow_flight_sql_odbc_shared
                    RUNTIME_DEPENDENCIES
                    PRE_EXCLUDE_REGEXES
                    "api-ms-.*"
                    "ext-ms-.*"
                    POST_EXCLUDE_REGEXES
                    ".*system32/.*\\.dll"
            RUNTIME DESTINATION bin COMPONENT ArrowFlightSQLODBC)

    set(CPACK_WIX_PROPERTY_ARPHELPLINK "https://community.dremio.com/")

    set(CPACK_WIX_EXTRA_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/install/windows/arrow-flight-sql-odbc.wxs")
    set(CPACK_WIX_PATCH_FILE
        "${CMAKE_CURRENT_SOURCE_DIR}/install/windows/arrow-flight-sql-odbc-patch.xml")

    set(CPACK_WIX_UI_BANNER
        "${CMAKE_CURRENT_SOURCE_DIR}/install/windows/arrow-wix-banner.bmp")
    set(ODBC_DOC_INSTALL_DIR "doc")
  else()
    set(ODBC_UNIX_FILE_NAME
        "ArrowFlightSQLODBC-${CPACK_PACKAGE_VERSION_MAJOR}.${ODBC_PACKAGE_VERSION_MINOR}.${ODBC_PACKAGE_VERSION_PATCH}"
    )
    if(APPLE)
      set(CPACK_PACKAGE_FILE_NAME "${ODBC_UNIX_FILE_NAME}")
      set(CPACK_PACKAGE_INSTALL_DIRECTORY "${CPACK_PACKAGE_NAME}")
      set(CPACK_PRODUCTBUILD_IDENTIFIER "com.dremio.arrow.flight.sql.odbc")

      set(CPACK_SET_DESTDIR ON)
      set(CPACK_INSTALL_PREFIX "/Library/ODBC")
      # Register ODBC after install
      set(CPACK_POSTFLIGHT_ARROWFLIGHTSQLODBC_SCRIPT
          "${CMAKE_CURRENT_SOURCE_DIR}/install/mac/postinstall")
      set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/install/mac/README.txt")
      set(CPACK_RESOURCE_FILE_WELCOME
          "${CMAKE_CURRENT_SOURCE_DIR}/install/mac/welcome.txt")

      set(ODBC_INSTALL_DIR "arrow-odbc/lib")
      set(ODBC_DOC_INSTALL_DIR "arrow-odbc/doc")
    else()
      # Linux
      # Only RPM is supported. If DEB support is needed, add new variable `ODBC_PACKAGE_FORMAT`
      # to differentiate installer format on Linux.
      set(CPACK_PACKAGE_INSTALL_DIRECTORY "${CPACK_PACKAGE_NAME}")
      set(CPACK_GENERATOR RPM)
      set(CPACK_RPM_FILE_NAME "${ODBC_UNIX_FILE_NAME}.rpm")

      # Set up install and uninstall scripts
      set(ODBC_INSTALL_SCRIPT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/install/unix")
      set_property(DIRECTORY
                   APPEND
                   PROPERTY CMAKE_CONFIGURE_DEPENDS
                            "${ODBC_INSTALL_SCRIPT_DIR}/install_odbc.sh"
                            "${ODBC_INSTALL_SCRIPT_DIR}/install_odbc_ini.sh")
      file(READ "${ODBC_INSTALL_SCRIPT_DIR}/install_odbc.sh" INSTALL_ODBC_SCRIPT)
      file(READ "${ODBC_INSTALL_SCRIPT_DIR}/install_odbc_ini.sh" INSTALL_ODBC_INI_SCRIPT)
      configure_file("${CMAKE_CURRENT_SOURCE_DIR}/install/linux/postinst.in"
                     "${CMAKE_CURRENT_BINARY_DIR}/postinst" @ONLY)
      set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE "${CMAKE_CURRENT_BINARY_DIR}/postinst")
      set(CPACK_RPM_POST_UNINSTALL_SCRIPT_FILE
          "${CMAKE_CURRENT_SOURCE_DIR}/install/linux/postrm")

      # Enable automatic shared libraries dependency detection
      set(CPACK_RPM_PACKAGE_AUTOREQ "yes")
      # Enable automatic provided libraries detection.
      set(CPACK_RPM_PACKAGE_AUTOPROV "yes")
      # unixODBC is required to run install script
      set(CPACK_RPM_PACKAGE_REQUIRES "unixODBC")
      set(CPACK_COMPONENTS_ALL_IN_ONE_PACKAGE 1)
      set(CPACK_RPM_COMPONENT_INSTALL ON)

      set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
      set(ODBC_INSTALL_DIR "lib64/arrow-odbc/lib")
      set(ODBC_DOC_INSTALL_DIR "lib64/arrow-odbc/doc")

      # Enable full RELRO
      target_link_options(arrow_flight_sql_odbc_shared PRIVATE "LINKER:-z,relro,-z,now")
      # Strip debug symbols from driver to reduce install size
      set(CPACK_STRIP_FILES ON)

      set(CPACK_RPM_PACKAGE_LICENSE "Apache-2.0")
      set(CPACK_RPM_PACKAGE_URL "http://dremio.com")
      set(CPACK_RPM_USER_FILELIST
          "%license ${CPACK_PACKAGING_INSTALL_PREFIX}/${ODBC_DOC_INSTALL_DIR}/LICENSE.txt"
          "%license ${CPACK_PACKAGING_INSTALL_PREFIX}/${ODBC_DOC_INSTALL_DIR}/NOTICE.txt")
    endif()

    # Install ODBC on unix
    install(TARGETS arrow_flight_sql_odbc_shared
            DESTINATION "${ODBC_INSTALL_DIR}"
            COMPONENT ArrowFlightSQLODBC)

    if(APPLE)
      # Install temporary driver registration scripts, they will be removed after driver registration is complete
      install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/install/unix/install_odbc.sh"
              DESTINATION "${ODBC_INSTALL_DIR}"
              COMPONENT ArrowFlightSQLODBC
              PERMISSIONS OWNER_EXECUTE
                          OWNER_WRITE
                          OWNER_READ
                          GROUP_EXECUTE
                          GROUP_READ
                          WORLD_EXECUTE
                          WORLD_READ)
      install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/install/unix/install_odbc_ini.sh"
              DESTINATION "${ODBC_INSTALL_DIR}"
              COMPONENT ArrowFlightSQLODBC
              PERMISSIONS OWNER_EXECUTE
                          OWNER_WRITE
                          OWNER_READ
                          GROUP_EXECUTE
                          GROUP_READ
                          WORLD_EXECUTE
                          WORLD_READ)
    endif()
  endif()

  # Install documentation files
  install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../LICENSE.txt"
                "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../NOTICE.txt"
                "${CMAKE_CURRENT_SOURCE_DIR}/connection-options.md"
          DESTINATION "${ODBC_DOC_INSTALL_DIR}"
          COMPONENT Docs)

  get_cmake_property(CPACK_COMPONENTS_ALL COMPONENTS)
  set(CPACK_COMPONENTS_ALL "ArrowFlightSQLODBC" "Docs")

  if(WIN32)
    # WiX msi installer on Windows
    # CPack is compatible with WiX V.5 and V.6
    set(CPACK_GENERATOR "WIX")
    set(CPACK_WIX_VERSION 4)

    # Upgrade GUID is required to be unchanged for ODBC installer to upgrade
    set(CPACK_WIX_UPGRADE_GUID "DBF27A18-F8BF-423F-9E3A-957414D52C4B")
  elseif(APPLE)
    # macOS
    set(CPACK_GENERATOR "productbuild")
  endif()

  # Load CPack after all CPACK* variables are set
  include(CPack)
  # The component name is part of the CPack file ID referenced in
  # install/windows/arrow-flight-sql-odbc.wxs (CM_FP_ArrowFlightSQLODBC.*).
  # Update the .wxs if it is renamed.
  cpack_add_component(ArrowFlightSQLODBC
                      DISPLAY_NAME "ODBC library"
                      DESCRIPTION "Apache Arrow Flight SQL ODBC library bin, required to install"
                      REQUIRED)
  cpack_add_component(Docs
                      DISPLAY_NAME "Documentation"
                      DESCRIPTION "Documentation for Apache Arrow Flight SQL ODBC Driver"
                      REQUIRED)
endif()
