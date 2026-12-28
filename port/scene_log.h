#pragma once
/* Tests: SLY4_SCENE_LOG=<file> records scenes and sounds against both clocks (scene_log.cpp). */
void scene_log_install();
void scene_log_frame();
/* SLY4_PARTICLE_LOG=<file> counts what the particle engine makes (particle_log.cpp). */
void particle_log_install();
