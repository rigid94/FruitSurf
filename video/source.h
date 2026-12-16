// source.h - a web video: the file at an address, downloaded ahead of the player, and the player reading it.
#pragma once
#include "player.h"
struct fs_video;
// Starts downloading. cookies: a "name=value; ..." line or "". NULL: no memory.
struct fs_video *fs_video_open(const char *url, const char *cookies);
// The player, once enough has come to make one; NULL before that, or when it can't be had (fs_video_error says why).
player *fs_video_player(struct fs_video *v);
void fs_video_error(struct fs_video *v, char *out, int cap);   // "" while all is well
void fs_video_close(struct fs_video *v);   // returns at once: what has to be waited for is waited for elsewhere
