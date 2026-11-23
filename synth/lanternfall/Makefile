# Lanternfall - synthetic test game. Plain make; the project's build driver
# passes CC and CFLAGS (opt level, -g, prefix map) on the command line.
CC ?= gcc
CFLAGS ?= -O0 -g -fno-omit-frame-pointer
STD = -std=gnu99
WARN = -Wall -Wextra

SRCS = lf_main.c lf_game.c lf_fixed.c lf_rand.c lf_mem.c lf_str.c lf_map.c lf_gen.c \
       lf_path.c lf_ent.c lf_phys.c lf_ai.c lf_player.c lf_items.c lf_build.c \
       lf_power.c lf_light.c lf_weather.c lf_econ.c lf_events.c lf_vm.c \
       lf_render.c lf_font.c lf_ui.c lf_particle.c lf_audio.c lf_save.c \
       lf_replay.c lf_hash.c lf_stats.c lf_quest.c lf_terrain.c lf_jobs.c lf_log.c \
       lf_research.c lf_spawn.c lf_check.c lf_fx.c
OBJS = $(SRCS:.c=.o)

lanternfall: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c lf.h
	$(CC) $(STD) $(WARN) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) lanternfall

.PHONY: clean
