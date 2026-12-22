# The editor uses this file when you press Build. It finds every .cpp file in the
# scripts folder by itself, so you only need to change something here if you want
# to add a library.
cmake_minimum_required(VERSION 3.28)
project(Game LANGUAGES CXX)

find_package(DitherEngine REQUIRED) # the editor says where it is
engine_add_game(game)
