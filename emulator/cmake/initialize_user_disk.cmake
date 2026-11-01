if(NOT DEFINED SOURCE_IMAGE OR NOT DEFINED USER_IMAGE)
    message(FATAL_ERROR "Missing source or user disk-image path")
endif()

if(NOT EXISTS "${SOURCE_IMAGE}")
    message(FATAL_ERROR "Base disk image does not exist: ${SOURCE_IMAGE}")
endif()

if(NOT EXISTS "${USER_IMAGE}")
    file(COPY_FILE "${SOURCE_IMAGE}" "${USER_IMAGE}")
    message(STATUS "Initialized persistent fheroes2 disk image: ${USER_IMAGE}")
else()
    message(STATUS "Keeping existing persistent fheroes2 disk image: ${USER_IMAGE}")
endif()

# A newer regenerated base image must not cause this command to run on every
# build. Touching the user image records that the base update was deliberately
# ignored without changing any of the user's data.
file(TOUCH "${USER_IMAGE}")
