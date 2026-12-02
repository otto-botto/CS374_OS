cmake_minimum_required(VERSION 4.1)
project(otp C)

set(CMAKE_C_STANDARD 99)

add_executable(otp keygen.c
        enc_server.c
        enc_client.c
        dec_server.c
        dec_client.c
        scratch_file.c)