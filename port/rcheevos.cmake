# rcheevos (MIT, RetroAchievements): the achievements client in the game process (port/docs/ACHIEVEMENTS.md).
# Fetched at a pinned commit (tag v12.5.0) and built from the list of files below, not through its own CMake, so
# that only the client, the runtime and the API go in: no hashing of files (the port hashes its disc itself),
# no RAIntegration, no external clients.
include(FetchContent)
set(XSG_RCHEEVOS_COMMIT 1433173220a7eaede6a9ed7a18e94117be1821e0 CACHE STRING "rcheevos commit (v12.5.0)")
FetchContent_Declare(rcheevos
  GIT_REPOSITORY https://github.com/RetroAchievements/rcheevos
  GIT_TAG ${XSG_RCHEEVOS_COMMIT}
  GIT_PROGRESS FALSE)
FetchContent_GetProperties(rcheevos)
if(NOT rcheevos_POPULATED)
  FetchContent_Populate(rcheevos)
endif()
set(_rc "${rcheevos_SOURCE_DIR}/src")
set(XSG_RCHEEVOS_SRCS
  ${_rc}/rc_client.c ${_rc}/rc_compat.c ${_rc}/rc_util.c ${_rc}/rc_version.c
  ${_rc}/rapi/rc_api_common.c ${_rc}/rapi/rc_api_info.c ${_rc}/rapi/rc_api_runtime.c ${_rc}/rapi/rc_api_user.c
  ${_rc}/rcheevos/alloc.c ${_rc}/rcheevos/condition.c ${_rc}/rcheevos/condset.c ${_rc}/rcheevos/consoleinfo.c
  ${_rc}/rcheevos/format.c ${_rc}/rcheevos/lboard.c ${_rc}/rcheevos/memref.c ${_rc}/rcheevos/operand.c
  ${_rc}/rcheevos/rc_validate.c ${_rc}/rcheevos/richpresence.c ${_rc}/rcheevos/runtime.c
  ${_rc}/rcheevos/runtime_progress.c ${_rc}/rcheevos/trigger.c ${_rc}/rcheevos/value.c
  ${_rc}/rhash/md5.c)
# src: ach_proof.c reads the conditions of an unlocked achievement
set(XSG_RCHEEVOS_INCS "${rcheevos_SOURCE_DIR}/include" "${_rc}/rhash" "${_rc}")
