"""Objects of the last build that the SPURS test needs: all but main, the input files and the game's lifted PPU code."""
import os
for d, _, files in os.walk("CMakeFiles/Sly4Recomp.dir"):
    for f in files:
        if f.endswith(".obj") and not f.startswith(("ppu_recomp_", "main.cpp", "game_script.cpp", "keys.cpp", "flip_book.cpp", "smoothing_start.cpp", "jump_step.cpp", "ship_sway.cpp", "scene_log.cpp", "particle_log.cpp", "motion.cpp", "menus.cpp", "coin_home.cpp")):
            print('"%s"' % os.path.join(d, f).replace("\\", "/"))
