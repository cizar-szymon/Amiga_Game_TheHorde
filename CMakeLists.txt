cmake_minimum_required(VERSION 3.16)
project(AmiHorde C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

find_package(SDL2 REQUIRED)

set(CORE_SOURCES
    src/core/rnd.c
    src/core/game.c
    src/core/assets.c
    src/core/terrain.c
    src/core/anim.c
    src/core/object.c
    src/core/palcycle.c
    src/core/hud.c
    src/core/vel.c
    src/core/tax.c
    src/core/shop.c
    src/core/savegame.c
    src/core/bugreport.c
    src/core/mouse.c
    src/core/title.c
    src/core/sound.c
    src/core/music.c
    src/core/video.c
    src/fmv/ratvid.c
    src/core/segue.c
    src/core/world.c
    src/core/chauncey.c
    src/core/step.c
    src/core/menu.c
    src/core/ambient.c
    src/core/hordling.c
    src/core/collide.c
    src/core/guard.c
    src/core/items.c
    src/core/cow.c
    src/core/wall.c
    src/core/season.c
    src/core/landgen.c
    src/core/village.c
    src/core/campaign.c
    src/core/msgbox.c
    src/core/pause.c
    src/core/newgame.c
    src/core/villager.c
    src/data/pkg.c
    src/data/sprite.c
    src/data/lzhuf.c
    src/data/exe.c)

add_executable(horde ${CORE_SOURCES} src/platform/host/main.c)
if(TARGET SDL2::SDL2main)
    target_link_libraries(horde PRIVATE SDL2::SDL2main)
endif()
target_link_libraries(horde PRIVATE SDL2::SDL2)
