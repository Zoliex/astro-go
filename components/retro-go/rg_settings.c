#include "rg_system.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <cJSON.h>

#define SETTINGS_BUNDLE_PATH RG_BASE_PATH_CONFIG "/settings.json"

static cJSON *config_root = NULL;
static cJSON *settings_bundle = NULL;
static time_t settings_bundle_mtime = 0;
static bool bundle_dirty = false;
static bool safe_mode = false;


static void load_settings_bundle(void)
{
    if (settings_bundle)
    {
        cJSON_Delete(settings_bundle);
        settings_bundle = NULL;
    }
    settings_bundle_mtime = 0;
    bundle_dirty = false;

    if (safe_mode || !rg_storage_ready())
        return;

    rg_stat_t st = rg_storage_stat(SETTINGS_BUNDLE_PATH);
    if (!st.exists)
    {
        bundle_dirty = true;
        return;
    }

    char *data = NULL;
    size_t data_len = 0;
    if (rg_storage_read_file(SETTINGS_BUNDLE_PATH, (void **)&data, &data_len, 0))
    {
        cJSON *parsed = cJSON_Parse(data);
        if (!parsed)
            parsed = cJSON_Parse(rg_json_fixup(data));
        if (parsed && cJSON_IsObject(parsed))
        {
            RG_LOGI("Settings bundle loaded: '%s'", SETTINGS_BUNDLE_PATH);
            settings_bundle = parsed;
            settings_bundle_mtime = st.mtime;
        }
        else
        {
            if (parsed)
                cJSON_Delete(parsed);
            RG_LOGE("Settings bundle parsing failed: '%s'", SETTINGS_BUNDLE_PATH);
            bundle_dirty = true;
        }
        free(data);
    }
    else
    {
        bundle_dirty = true;
    }
}

static cJSON *json_root(const char *name, bool set_dirty)
{
    if (!config_root)
        return NULL;

    if (name == NS_GLOBAL)
        name = "global";
    else if (name == NS_APP)
        name = rg_system_get_app()->configNs;
    else if (name == NS_FILE)
        name = rg_basename(rg_system_get_app()->romPath);
    else if (name == NS_WIFI)
        name = "wifi";
    else if (name == NS_BOOT)
        name = "boot";

    cJSON *branch = cJSON_GetObjectItem(config_root, name);
    if (!branch)
    {
        branch = cJSON_AddObjectToObject(config_root, name);
        cJSON_AddStringToObject(branch, "namespace", name);
        cJSON_AddNumberToObject(branch, "changed", 0);
        if (!safe_mode)
        {
            bool is_boot = (strcmp(name, "boot") == 0);
            char pathbuf[RG_PATH_MAX];
            snprintf(pathbuf, RG_PATH_MAX, "%s/%s.json", RG_BASE_PATH_CONFIG, name);
            rg_stat_t legacy_st = rg_storage_stat(pathbuf);
            cJSON *bundled = (!is_boot && settings_bundle) ? cJSON_GetObjectItem(settings_bundle, name) : NULL;

            if (bundled && cJSON_IsObject(bundled) && (!legacy_st.exists || settings_bundle_mtime >= legacy_st.mtime))
            {
                cJSON_AddItemToObject(branch, "values", cJSON_Duplicate(bundled, 1));
                if (!legacy_st.exists || settings_bundle_mtime > legacy_st.mtime)
                    cJSON_SetNumberHelper(cJSON_GetObjectItem(branch, "changed"), 1);
            }
            else if (legacy_st.exists)
            {
                char *data = NULL;
                size_t data_len = 0;
                if (rg_storage_read_file(pathbuf, (void **)&data, &data_len, 0))
                {
                    cJSON *values = cJSON_Parse(data);
                    if (!values) // Parse failure, clean the markup and try again
                        values = cJSON_Parse(rg_json_fixup(data));
                    if (values)
                    {
                        RG_LOGI("Config file loaded: '%s'", pathbuf);
                        cJSON_AddItemToObject(branch, "values", values);
                        if (!is_boot)
                            bundle_dirty = true;
                    }
                    else
                        RG_LOGE("Config file parsing failed: '%s'", pathbuf);
                    free(data);
                }
            }
        }
    }

    cJSON *root = cJSON_GetObjectItem(branch, "values");
    if (!cJSON_IsObject(root))
    {
        cJSON_DeleteItemFromObject(branch, "values");
        root = cJSON_AddObjectToObject(branch, "values");
    }

    if (set_dirty)
    {
        cJSON_SetNumberHelper(cJSON_GetObjectItem(branch, "changed"), 1);
    }

    return root;
}

static void update_value(const char *section, const char *key, cJSON *new_value)
{
    cJSON *obj = cJSON_GetObjectItem(json_root(section, 0), key);
    if (obj == NULL)
        cJSON_AddItemToObject(json_root(section, 1), key, new_value);
    else if (!cJSON_Compare(obj, new_value, true))
        cJSON_ReplaceItemInObject(json_root(section, 1), key, new_value);
    else
        cJSON_Delete(new_value);
}

void rg_settings_init(bool _safe_mode)
{
    if (config_root)
    {
        cJSON_Delete(config_root);
        config_root = NULL;
    }
    config_root = cJSON_CreateObject();
    safe_mode = _safe_mode;
    load_settings_bundle();
    json_root(NS_GLOBAL, 0);
    json_root(NS_BOOT, 0);
}

void rg_settings_reload(void)
{
    if (safe_mode || !rg_storage_ready())
        return;
    rg_settings_init(false);
}

void rg_settings_commit(void)
{
    if (!config_root || safe_mode)
        return;

    bool any_non_boot_changed = false;

    for (cJSON *branch = config_root->child; branch; branch = branch->next)
    {
        char *name = cJSON_GetStringValue(cJSON_GetObjectItem(branch, "namespace"));
        int changed = cJSON_GetNumberValue(cJSON_GetObjectItem(branch, "changed"));

        if (!changed || !name)
            continue;

        if (strcmp(name, "boot") != 0)
            any_non_boot_changed = true;

        char *buffer = cJSON_Print(cJSON_GetObjectItem(branch, "values"));
        if (!buffer)
            continue;

        size_t buffer_len = strlen(buffer);

        char pathbuf[RG_PATH_MAX];
        snprintf(pathbuf, RG_PATH_MAX, "%s/%s.json", RG_BASE_PATH_CONFIG, name);
        if (rg_storage_write_file(pathbuf, buffer, buffer_len, 0) ||
            (rg_storage_mkdir(rg_dirname(pathbuf)) && rg_storage_write_file(pathbuf, buffer, buffer_len, 0)))
        {
            cJSON_SetNumberHelper(cJSON_GetObjectItem(branch, "changed"), 0);
        }

        cJSON_free(buffer);
    }

    if (rg_storage_ready() && (any_non_boot_changed || bundle_dirty || !rg_storage_exists(SETTINGS_BUNDLE_PATH)))
    {
        if (!settings_bundle || !cJSON_IsObject(settings_bundle))
        {
            if (settings_bundle)
                cJSON_Delete(settings_bundle);
            settings_bundle = cJSON_CreateObject();
        }

        for (cJSON *branch = config_root->child; branch; branch = branch->next)
        {
            char *name = cJSON_GetStringValue(cJSON_GetObjectItem(branch, "namespace"));
            cJSON *values = cJSON_GetObjectItem(branch, "values");
            if (!name || strcmp(name, "boot") == 0 || !values || !cJSON_IsObject(values))
                continue;
            cJSON_DeleteItemFromObject(settings_bundle, name);
            cJSON_AddItemToObject(settings_bundle, name, cJSON_Duplicate(values, 1));
        }

        char *bundle_buf = cJSON_Print(settings_bundle);
        if (bundle_buf)
        {
            size_t bundle_len = strlen(bundle_buf);
            if (rg_storage_write_file(SETTINGS_BUNDLE_PATH, bundle_buf, bundle_len, RG_FILE_ATOMIC_WRITE) ||
                (rg_storage_mkdir(RG_BASE_PATH_CONFIG) &&
                 rg_storage_write_file(SETTINGS_BUNDLE_PATH, bundle_buf, bundle_len, RG_FILE_ATOMIC_WRITE)))
            {
                settings_bundle_mtime = rg_storage_stat(SETTINGS_BUNDLE_PATH).mtime;
                bundle_dirty = false;
            }
            cJSON_free(bundle_buf);
        }
    }

    rg_storage_commit();
}

void rg_settings_reset(void)
{
    RG_LOGI("Clearing settings...\n");
    rg_storage_delete(RG_BASE_PATH_CONFIG);
    rg_storage_mkdir(RG_BASE_PATH_CONFIG);
    if (config_root)
    {
        cJSON_Delete(config_root);
        config_root = cJSON_CreateObject();
    }
    if (settings_bundle)
    {
        cJSON_Delete(settings_bundle);
        settings_bundle = NULL;
    }
    settings_bundle_mtime = 0;
    bundle_dirty = true;
}

bool rg_settings_get_boolean(const char *section, const char *key, bool default_value)
{
    cJSON *obj = cJSON_GetObjectItem(json_root(section, 0), key);
    if (cJSON_IsNumber(obj)) // Backwards compatible with plain numbers
        return obj->valueint != 0;
    return cJSON_IsBool(obj) ? cJSON_IsTrue(obj) : default_value;
}

void rg_settings_set_boolean(const char *section, const char *key, bool value)
{
    update_value(section, key, cJSON_CreateBool(value));
}

double rg_settings_get_number(const char *section, const char *key, double default_value)
{
    cJSON *obj = cJSON_GetObjectItem(json_root(section, 0), key);
    return cJSON_IsNumber(obj) ? obj->valuedouble : default_value;
}

void rg_settings_set_number(const char *section, const char *key, double value)
{
    update_value(section, key, cJSON_CreateNumber(value));
}

char *rg_settings_get_string(const char *section, const char *key, const char *default_value)
{
    cJSON *obj = cJSON_GetObjectItem(json_root(section, 0), key);
    if (cJSON_IsString(obj))
        return strdup(obj->valuestring);
    return default_value ? strdup(default_value) : NULL;
}

void rg_settings_set_string(const char *section, const char *key, const char *value)
{
    update_value(section, key, value ? cJSON_CreateString(value) : cJSON_CreateNull());
}

void rg_settings_delete(const char *section, const char *key)
{
    cJSON_DeleteItemFromObject(json_root(section, 1), key);
}

bool rg_settings_exists(const char *section, const char *key)
{
    return cJSON_GetObjectItem(json_root(section, 0), key) != NULL;
}
