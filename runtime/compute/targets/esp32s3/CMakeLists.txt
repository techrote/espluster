cmake_minimum_required(VERSION 3.16)
set(CM_SOURCE_SHA "unverified-local-build" CACHE STRING "Exact source revision")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(espl_compute_s3_client)
