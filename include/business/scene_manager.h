#ifndef OTSL_SCENE_MANAGER_H
#define OTSL_SCENE_MANAGER_H

int scene_manager_sync_scenes(const char *json_scenes);
int scene_manager_execute(const char *scene_id);

#endif
