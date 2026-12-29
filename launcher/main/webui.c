#include "rg_system.h"
#include "gui.h"

#ifdef RG_ENABLE_NETWORKING
#include <esp_http_server.h>
#include <dirent.h>
#include <stdio.h>
#include <cJSON.h>
#include <ctype.h>

// static const char webui_html[];
#include "webui.html.h"

static httpd_handle_t server;
static char *http_buffer;

static void set_cors_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
}

static esp_err_t send_json_response(httpd_req_t *req, cJSON *root, const char *status)
{
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!text)
        return ESP_FAIL;
    set_cors_headers(req);
    if (status)
        httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_sendstr(req, text);
    free(text);
    return err;
}

static bool is_safe_sd_path(const char *path)
{
    if (!path || !path[0])
        return false;
    const size_t root_len = strlen(RG_STORAGE_ROOT);
    if (strncmp(path, RG_STORAGE_ROOT, root_len) != 0)
        return false;
    if (path[root_len] != '/' && path[root_len] != '\0')
        return false;
    if (strstr(path, "..") != NULL)
        return false;
    return true;
}

static char *urldecode(const char *str)
{
    char *new_string = strdup(str);
    char *ptr = new_string;
    while (ptr[0] && ptr[1] && ptr[2])
    {
        if (ptr[0] == '%' && isxdigit((unsigned char)ptr[1]) && isxdigit((unsigned char)ptr[2]))
        {
            char hex[] = {ptr[1], ptr[2], 0};
            *ptr = strtol(hex, NULL, 16);
            memmove(ptr + 1, ptr + 3, strlen(ptr + 3) + 1);
        }
        ptr++;
    }
    return new_string;
}

static int add_file(const rg_scandir_t *entry, void *arg)
{
    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "name", entry->basename);
    cJSON_AddNumberToObject(obj, "size", entry->size);
    cJSON_AddNumberToObject(obj, "mtime", entry->mtime);
    // cJSON_AddBoolToObject(obj, "is_file", entry->is_file);
    cJSON_AddBoolToObject(obj, "is_dir", entry->is_dir);
    cJSON_AddItemToArray((cJSON *)arg, obj);
    return RG_SCANDIR_CONTINUE;
}

static esp_err_t http_api_handler(httpd_req_t *req)
{
    char http_buffer[1024] = {0};
    bool success = false;
    FILE *fp;

    if (httpd_req_recv(req, http_buffer, sizeof(http_buffer)) < 2)
        return ESP_FAIL;

    cJSON *content = cJSON_Parse(http_buffer);
    if (!content)
        return ESP_FAIL;

    const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItem(content, "cmd")) ?: "-";
    const char *arg1 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg1")) ?: "";
    const char *arg2 = cJSON_GetStringValue(cJSON_GetObjectItem(content, "arg2")) ?: "";

    cJSON *response = cJSON_CreateObject();

    gui.http_lock = true;

    if (strcmp(cmd, "list") == 0)
    {
        cJSON *array = cJSON_AddArrayToObject(response, "files");
        success = array && rg_storage_scandir(arg1, add_file, array, RG_SCANDIR_SORT | RG_SCANDIR_STAT);
    }
    else if (strcmp(cmd, "rename") == 0)
    {
        success = rename(arg1, arg2) == 0;
        gui_invalidate();
    }
    else if (strcmp(cmd, "delete") == 0)
    {
        success = rg_storage_delete(arg1);
        gui_invalidate();
    }
    else if (strcmp(cmd, "mkdir") == 0)
    {
        success = rg_storage_mkdir(arg1);
        gui_invalidate();
    }
    else if (strcmp(cmd, "touch") == 0)
    {
        success = (fp = fopen(arg1, "wb")) && fclose(fp) == 0;
        gui_invalidate();
    }

    gui.http_lock = false;

    cJSON_AddBoolToObject(response, "success", success);

    char *response_text = cJSON_Print(response);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, response_text);
    free(response_text);

    cJSON_Delete(response);
    cJSON_Delete(content);

    return ESP_OK;
}

static esp_err_t http_upload_handler(httpd_req_t *req)
{
    char *filename = urldecode(req->uri);
    bool success = false;
    RG_LOGI("Receiving file: %s", filename);

    gui.http_lock = true;
    rg_task_delay(100);

    FILE *fp = fopen(filename, "wb");
    if (!fp)
        goto _done;

    size_t received = 0;

    while (received < req->content_len)
    {
        int length = httpd_req_recv(req, http_buffer, 0x8000);
        if (length <= 0)
            break;
        if (!fwrite(http_buffer, length, 1, fp))
        {
            RG_LOGE("Write failure at %d bytes", received);
            break;
        }
        received += length;
        rg_task_yield();
    }

    fclose(fp);

    RG_LOGI("Received %d/%d bytes", received, req->content_len);
    success = received == req->content_len;

    gui.http_lock = false;
    gui_invalidate();

_done:
    if (!success)
    {
        RG_LOGE("File receive error!");
        httpd_resp_sendstr(req, "ERROR");
        remove(filename);
        free(filename);
        return ESP_FAIL;
    }
    httpd_resp_sendstr(req, "OK");
    free(filename);
    return ESP_OK;
}

static esp_err_t http_download_handler(httpd_req_t *req)
{
    char *filename = urldecode(req->uri);
    FILE *fp;

    RG_LOGI("Serving file: %s", filename);

    gui.http_lock = true;

    if ((fp = fopen(filename, "rb")))
    {
        if (rg_extension_match(filename, "json log txt"))
            httpd_resp_set_type(req, "text/plain");
        else if (rg_extension_match(filename, "png") == 0)
            httpd_resp_set_type(req, "image/png");
        else if (rg_extension_match(filename, "jpg") == 0)
            httpd_resp_set_type(req, "image/jpg");
        else
            httpd_resp_set_type(req, "application/binary");

        for (size_t len; (len = fread(http_buffer, 1, 0x8000, fp));)
        {
            httpd_resp_send_chunk(req, http_buffer, len);
            rg_task_yield();
        }

        httpd_resp_send_chunk(req, NULL, 0);
        fclose(fp);
    }
    else
    {
        httpd_resp_send_404(req);
    }
    free(filename);

    gui.http_lock = false;

    return ESP_OK;
}

static char *extract_query_path(httpd_req_t *req, const char *fallback)
{
    size_t qlen = httpd_req_get_url_query_len(req);
    if (qlen == 0)
        return fallback ? strdup(fallback) : NULL;

    char *query = malloc(qlen + 1);
    if (!query)
        return NULL;

    if (httpd_req_get_url_query_str(req, query, qlen + 1) != ESP_OK)
    {
        free(query);
        return fallback ? strdup(fallback) : NULL;
    }

    char encoded[RG_PATH_MAX * 2] = {0};
    if (httpd_query_key_value(query, "path", encoded, sizeof(encoded)) != ESP_OK)
    {
        free(query);
        return fallback ? strdup(fallback) : NULL;
    }
    free(query);
    return urldecode(encoded);
}

static int add_game_entry_cb(const rg_scandir_t *entry, void *arg)
{
    if (entry->basename[0] == '.')
        return RG_SCANDIR_SKIP;
    if (!entry->is_file)
        return RG_SCANDIR_CONTINUE;

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "name", entry->basename);
    cJSON_AddNumberToObject(obj, "size", (double)entry->size);
    cJSON_AddStringToObject(obj, "path", entry->path);
    cJSON_AddItemToArray((cJSON *)arg, obj);
    return RG_SCANDIR_CONTINUE;
}

static esp_err_t http_v1_options_handler(httpd_req_t *req)
{
    set_cors_headers(req);
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t http_v1_status_handler(httpd_req_t *req)
{
    const rg_app_t *app = rg_system_get_app();
    rg_battery_t batt = rg_input_read_battery();
    rg_network_t net = rg_network_get_info();
    int64_t free_bytes = rg_storage_ready() ? rg_storage_get_free_space(RG_STORAGE_ROOT) : 0;

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "device", RG_TARGET_NAME);
    cJSON_AddStringToObject(root, "version", app ? app->version : "unknown");
    cJSON_AddStringToObject(root, "protocol", "1.0");

    cJSON *jbatt = cJSON_AddObjectToObject(root, "battery");
    cJSON_AddBoolToObject(jbatt, "present", batt.present);
    cJSON_AddNumberToObject(jbatt, "level", (int)(batt.level + 0.5f));
    cJSON_AddNumberToObject(jbatt, "volts", (double)batt.volts);
    cJSON_AddBoolToObject(jbatt, "charging", batt.charging);

    cJSON *jstor = cJSON_AddObjectToObject(root, "storage");
    cJSON_AddBoolToObject(jstor, "ready", rg_storage_ready());
    cJSON_AddStringToObject(jstor, "root", RG_STORAGE_ROOT);
    cJSON_AddNumberToObject(jstor, "free_bytes", (double)free_bytes);

    cJSON *jwifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddNumberToObject(jwifi, "state", net.state);
    cJSON_AddStringToObject(jwifi, "ssid", net.name);
    cJSON_AddStringToObject(jwifi, "ip", net.ip_addr);
    cJSON_AddNumberToObject(jwifi, "rssi", net.rssi);

    cJSON *jtr = cJSON_AddObjectToObject(root, "transports");
    cJSON_AddBoolToObject(jtr, "wifi_http", true);
    cJSON_AddBoolToObject(jtr, "ble", false);

    return send_json_response(req, root, NULL);
}

static esp_err_t http_v1_games_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *consoles = cJSON_AddArrayToObject(root, "consoles");

    gui.http_lock = true;
    for (size_t i = 0; i < gui.tabs_count; ++i)
    {
        tab_t *tab = gui.tabs[i];
        if (!tab)
            continue;
        if (strcasecmp(tab->name, "all") == 0 ||
            strcasecmp(tab->name, "favorite") == 0 ||
            strcasecmp(tab->name, "recent") == 0 ||
            strcasecmp(tab->name, "settings") == 0)
            continue;

        char folder[RG_PATH_MAX];
        snprintf(folder, sizeof(folder), "%s/%s", RG_BASE_PATH_ROMS, tab->name);
        if (!rg_storage_exists(folder))
            continue;

        cJSON *jc = cJSON_CreateObject();
        cJSON_AddStringToObject(jc, "id", tab->name);
        cJSON_AddStringToObject(jc, "name", tab->desc);
        cJSON_AddStringToObject(jc, "folder", folder);
        cJSON *jgames = cJSON_AddArrayToObject(jc, "games");
        rg_storage_scandir(folder, add_game_entry_cb, jgames, RG_SCANDIR_SORT | RG_SCANDIR_STAT | RG_SCANDIR_RECURSIVE);
        cJSON_AddItemToArray(consoles, jc);
    }
    gui.http_lock = false;

    return send_json_response(req, root, NULL);
}

static esp_err_t http_v1_files_get_handler(httpd_req_t *req)
{
    char *path = extract_query_path(req, RG_STORAGE_ROOT);
    if (!is_safe_sd_path(path))
    {
        free(path);
        cJSON *err = cJSON_CreateObject();
        cJSON_AddBoolToObject(err, "success", false);
        cJSON_AddStringToObject(err, "error", "Invalid path");
        return send_json_response(req, err, "400 Bad Request");
    }

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "path", path);
    cJSON *entries = cJSON_AddArrayToObject(root, "entries");

    gui.http_lock = true;
    bool ok = rg_storage_scandir(path, add_file, entries, RG_SCANDIR_SORT | RG_SCANDIR_STAT);
    gui.http_lock = false;

    cJSON_AddBoolToObject(root, "success", ok);
    free(path);
    return send_json_response(req, root, ok ? NULL : "404 Not Found");
}

static esp_err_t http_v1_files_upload_handler(httpd_req_t *req)
{
    char *path = extract_query_path(req, NULL);
    if (!is_safe_sd_path(path))
    {
        free(path);
        cJSON *err = cJSON_CreateObject();
        cJSON_AddBoolToObject(err, "success", false);
        cJSON_AddStringToObject(err, "error", "Invalid or missing ?path=");
        return send_json_response(req, err, "400 Bad Request");
    }

    char *parent = strdup(path);
    if (parent)
    {
        char *slash = strrchr(parent, '/');
        if (slash && slash > parent + strlen(RG_STORAGE_ROOT))
        {
            *slash = 0;
            rg_storage_mkdir(parent);
        }
        free(parent);
    }

    gui.http_lock = true;
    rg_task_delay(50);

    bool success = false;
    size_t received = 0;
    FILE *fp = fopen(path, "wb");
    if (fp && http_buffer)
    {
        while (received < req->content_len)
        {
            int to_read = (int)RG_MIN((size_t)0x8000, req->content_len - received);
            int length = httpd_req_recv(req, http_buffer, to_read);
            if (length <= 0)
            {
                if (length == HTTPD_SOCK_ERR_TIMEOUT)
                    continue;
                break;
            }
            if (!fwrite(http_buffer, length, 1, fp))
                break;
            received += (size_t)length;
            rg_task_yield();
        }
        fclose(fp);
        success = (received == req->content_len);
    }
    else if (fp)
    {
        fclose(fp);
    }

    if (!success)
        remove(path);

    gui.http_lock = false;
    if (success)
        gui_invalidate();

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "success", success);
    cJSON_AddStringToObject(root, "path", path);
    cJSON_AddNumberToObject(root, "bytes", (double)received);
    free(path);
    return send_json_response(req, root, success ? NULL : "500 Internal Server Error");
}

static esp_err_t http_v1_files_delete_handler(httpd_req_t *req)
{
    char *path = extract_query_path(req, NULL);
    if (!is_safe_sd_path(path) || strcmp(path, RG_STORAGE_ROOT) == 0)
    {
        free(path);
        cJSON *err = cJSON_CreateObject();
        cJSON_AddBoolToObject(err, "success", false);
        cJSON_AddStringToObject(err, "error", "Invalid or protected path");
        return send_json_response(req, err, "400 Bad Request");
    }

    gui.http_lock = true;
    bool ok = rg_storage_delete(path);
    gui.http_lock = false;
    if (ok)
        gui_invalidate();

    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "success", ok);
    cJSON_AddStringToObject(root, "path", path);
    free(path);
    return send_json_response(req, root, ok ? NULL : "404 Not Found");
}

static esp_err_t http_get_handler(httpd_req_t *req)
{
    httpd_resp_sendstr(req, webui_html);
    return ESP_OK;
}

void webui_stop(void)
{
    if (!server) // Already stopped
        return;

    httpd_stop(server);
    server = NULL;

    free(http_buffer);
    http_buffer = NULL;
}

void webui_start(void)
{
    if (server) // Already started
        return;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_uri_handlers = 14;

    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK)
    {
        RG_LOGE("Failed to start webserver: 0x%03X", err);
        return;
    }

    http_buffer = malloc(0x10000);

    // Mobile Companion API v1 (must be registered BEFORE wildcard "/*" routes)
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api/v1/*",
        .method    = HTTP_OPTIONS,
        .handler   = http_v1_options_handler,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api/v1/status",
        .method    = HTTP_GET,
        .handler   = http_v1_status_handler,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api/v1/games",
        .method    = HTTP_GET,
        .handler   = http_v1_games_handler,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api/v1/files",
        .method    = HTTP_GET,
        .handler   = http_v1_files_get_handler,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api/v1/files",
        .method    = HTTP_PUT,
        .handler   = http_v1_files_upload_handler,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api/v1/files",
        .method    = HTTP_POST,
        .handler   = http_v1_files_upload_handler,
    });
    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api/v1/files",
        .method    = HTTP_DELETE,
        .handler   = http_v1_files_delete_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/",
        .method    = HTTP_GET,
        .handler   = http_get_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/api",
        .method    = HTTP_POST,
        .handler   = http_api_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/*",
        .method    = HTTP_GET,
        .handler   = http_download_handler,
    });

    httpd_register_uri_handler(server, &(httpd_uri_t){
        .uri       = "/*",
        .method    = HTTP_PUT,
        .handler   = http_upload_handler,
    });

    RG_ASSERT(http_buffer && server, "Something went wrong starting server");
    RG_LOGI("Web server started (API v1 ready)");
}

#endif
