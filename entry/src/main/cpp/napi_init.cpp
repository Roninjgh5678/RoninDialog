#include "httplib.h"
#include "napi/native_api.h"
#include <hilog/log.h>
#include <string>
#include <fstream>
#include <sys/stat.h>
#include <thread>
#include <memory>
#include <atomic>
#include <mutex>
#include <map>

#define LOG_TAG "HttpDemo"

// ========== 下载控制状态 ==========
enum DownloadState {
    DOWNLOAD_IDLE = 0,
    DOWNLOAD_RUNNING = 1,
    DOWNLOAD_PAUSED = 2,
    DOWNLOAD_CANCELLED = 3
};

// ========== 进度数据结构 ==========
struct ProgressData {
    int64_t downloaded;
    int64_t total;
    int progress_percent;
};

// ========== 下载任务控制器 ==========
class DownloadController {
public:
    std::atomic<DownloadState> state{DOWNLOAD_IDLE};
    std::atomic<bool> should_cancel{false};
    std::string download_id;
    std::string file_path;
    int64_t downloaded_size = 0;
    int64_t total_size = 0;
    std::mutex mutex;
    
    DownloadController(const std::string& id, const std::string& path) 
        : download_id(id), file_path(path) {}
};

// 全局下载控制器映射
static std::map<std::string, std::shared_ptr<DownloadController>> g_download_controllers;
static std::mutex g_controllers_mutex;

// ========== 异步执行结构体 ==========
struct AsyncWorkData {
    napi_async_work work;
    napi_deferred deferred;
    napi_threadsafe_function tsfn;
    std::string url;
    std::string file_path;
    std::string download_id;
    std::string result;
    int error_code;
    napi_env env;
    std::shared_ptr<DownloadController> controller;
};

// ========== URL解析函数 ==========
static bool ParseUrl(const std::string& url_str, std::string& protocol, 
                   std::string& host, std::string& path) {
    size_t protocol_pos = url_str.find("://");
    if (protocol_pos == std::string::npos) {
        return false;
    }
    protocol = url_str.substr(0, protocol_pos);
    std::string host_and_path = url_str.substr(protocol_pos + 3);
    size_t path_pos = host_and_path.find('/');
    host = (path_pos == std::string::npos) ? host_and_path : host_and_path.substr(0, path_pos);
    path = (path_pos == std::string::npos) ? "/" : host_and_path.substr(path_pos);
    return true;
}

// ========== 异步GET请求 - 工作线程执行函数 ==========
static void HttpGetStringExecute(napi_env env, void* data) {
    AsyncWorkData* work_data = static_cast<AsyncWorkData*>(data);
    
    try {
        std::string protocol, host, path;
        if (!ParseUrl(work_data->url, protocol, host, path)) {
            work_data->error_code = -1;
            work_data->result = "无效的URL格式";
            return;
        }

        httplib::Client cli(host.c_str());
        cli.set_connection_timeout(10);
        cli.set_read_timeout(30);
        
        auto res = cli.Get(path.c_str());
        
        if (res) {
            if (res->status == 200) {
                work_data->result = res->body;
                work_data->error_code = 0;
                OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, 
                           "GET成功,数据大小: %{public}zu 字节", res->body.size());
            } else {
                work_data->error_code = res->status;
                work_data->result = "HTTP错误: " + std::to_string(res->status);
            }
        } else {
            work_data->error_code = -2;
            work_data->result = "网络请求失败";
        }
        
    } catch (const std::exception& e) {
        work_data->error_code = -3;
        work_data->result = "异常: " + std::string(e.what());
        OH_LOG_Print(LOG_APP, LOG_ERROR, 0, LOG_TAG, "HTTP GET异常: %{public}s", e.what());
    }
}

// ========== 异步GET请求 - 完成回调 ==========
static void HttpGetStringComplete(napi_env env, napi_status status, void* data) {
    AsyncWorkData* work_data = static_cast<AsyncWorkData*>(data);
    
    napi_value result;
    if (work_data->error_code == 0) {
        napi_create_string_utf8(env, work_data->result.c_str(), 
                               work_data->result.length(), &result);
        napi_resolve_deferred(env, work_data->deferred, result);
    } else {
        napi_value error_msg;
        napi_create_string_utf8(env, work_data->result.c_str(), NAPI_AUTO_LENGTH, &error_msg);
        napi_reject_deferred(env, work_data->deferred, error_msg);
    }
    
    napi_delete_async_work(env, work_data->work);
    delete work_data;
}

// ========== 异步GET接口 ==========
static napi_value HttpGetString(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    char url[1024] = {0};
    size_t url_len = 0;

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    
    if (argc < 1) {
        napi_throw_error(env, nullptr, "HttpGetString需要URL参数");
        return nullptr;
    }

    napi_get_value_string_utf8(env, args[0], url, sizeof(url) - 1, &url_len);
    
    napi_value promise;
    napi_deferred deferred;
    napi_create_promise(env, &deferred, &promise);
    
    AsyncWorkData* work_data = new AsyncWorkData();
    work_data->deferred = deferred;
    work_data->url = url;
    work_data->env = env;
    work_data->error_code = 0;
    work_data->tsfn = nullptr;
    
    napi_value work_name;
    napi_create_string_utf8(env, "HttpGetString", NAPI_AUTO_LENGTH, &work_name);
    
    napi_create_async_work(
        env, nullptr, work_name,
        HttpGetStringExecute,
        HttpGetStringComplete,
        work_data,
        &work_data->work
    );
    
    napi_queue_async_work(env, work_data->work);
    
    return promise;
}

// ========== 线程安全函数回调 ==========
static void CallJsProgressCallback(napi_env env, napi_value js_callback, 
                                   void* context, void* data) {
    if (env == nullptr || js_callback == nullptr) {
        return;
    }
    
    ProgressData* progress = static_cast<ProgressData*>(data);
    
    napi_value progress_obj;
    napi_create_object(env, &progress_obj);
    
    napi_value downloaded, total, percent;
    napi_create_int64(env, progress->downloaded, &downloaded);
    napi_create_int64(env, progress->total, &total);
    napi_create_int32(env, progress->progress_percent, &percent);
    
    napi_set_named_property(env, progress_obj, "downloaded", downloaded);
    napi_set_named_property(env, progress_obj, "total", total);
    napi_set_named_property(env, progress_obj, "percent", percent);
    
    napi_value undefined;
    napi_get_undefined(env, &undefined);
    napi_value result;
    napi_call_function(env, undefined, js_callback, 1, &progress_obj, &result);
    
    delete progress;
}

// ========== 异步文件下载 - 工作线程执行(支持断点续传) ==========
static void DownloadFileExecute(napi_env env, void* data) {
    AsyncWorkData* work_data = static_cast<AsyncWorkData*>(data);
    auto controller = work_data->controller;
    
    try {
        std::string protocol, host, path;
        if (!ParseUrl(work_data->url, protocol, host, path)) {
            work_data->error_code = -1;
            work_data->result = "无效的URL格式";
            return;
        }

        // 检查文件是否已存在,获取已下载大小
        int64_t existing_size = 0;
        struct stat file_stat;
        if (stat(work_data->file_path.c_str(), &file_stat) == 0) {
            existing_size = file_stat.st_size;
            controller->downloaded_size = existing_size;
            OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, 
                       "检测到已存在文件,大小: %{public}lld 字节", (long long)existing_size);
        }
        
        httplib::Client cli(host.c_str());
        cli.set_connection_timeout(10);
        cli.set_read_timeout(60);
        
        // 设置下载状态为运行中
        controller->state = DOWNLOAD_RUNNING;
        
        // 如果有已下载部分,使用Range请求断点续传
        httplib::Headers headers;
        if (existing_size > 0) {
            headers.emplace("Range", "bytes=" + std::to_string(existing_size) + "-");
            OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, 
                       "使用断点续传,从 %{public}lld 字节开始", (long long)existing_size);
        }
        
        auto res = cli.Get(path.c_str(), headers,
            [&](const httplib::Response& response) {
                // 检查是否取消
                if (controller->should_cancel) {
                    OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, "下载被取消");
                    return false;
                }
                
                // 获取文件总大小
                if (response.has_header("Content-Length")) {
                    int64_t content_length = std::stoll(response.get_header_value("Content-Length"));
                    controller->total_size = existing_size + content_length;
                    OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, 
                               "文件总大小: %{public}lld 字节", (long long)controller->total_size);
                } else if (response.has_header("Content-Range")) {
                    // Content-Range: bytes 1024-2047/2048
                    std::string range_str = response.get_header_value("Content-Range");
                    size_t slash_pos = range_str.find('/');
                    if (slash_pos != std::string::npos) {
                        controller->total_size = std::stoll(range_str.substr(slash_pos + 1));
                    }
                }
                
                return response.status == 200 || response.status == 206; // 206 Partial Content
            }, 
            [&](const char* data, size_t data_length) {
                // 检查是否需要暂停
                while (controller->state == DOWNLOAD_PAUSED) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    // 在暂停期间检查是否取消
                    if (controller->should_cancel) {
                        return false;
                    }
                }
                
                // 检查是否取消
                if (controller->should_cancel) {
                    return false;
                }
                
                // 写入文件(追加模式)
                std::ofstream file(work_data->file_path, std::ios::binary | std::ios::app);
                if (!file.is_open()) {
                    OH_LOG_Print(LOG_APP, LOG_ERROR, 0, LOG_TAG, "无法打开文件写入");
                    return false;
                }
                file.write(data, data_length);
                file.close();
                
                // 更新已下载大小
                controller->downloaded_size += data_length;
                
                // 计算进度并回调
                if (work_data->tsfn != nullptr && controller->total_size > 0) {
                    int progress_percent = (int)((controller->downloaded_size * 100) / controller->total_size);
                    
                    ProgressData* progress = new ProgressData();
                    progress->downloaded = controller->downloaded_size;
                    progress->total = controller->total_size;
                    progress->progress_percent = progress_percent;
                    
                    napi_call_threadsafe_function(work_data->tsfn, progress, napi_tsfn_nonblocking);
                    
                    OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, 
                               "下载进度: %{public}d%% (%{public}lld/%{public}lld)", 
                               progress_percent, (long long)controller->downloaded_size, 
                               (long long)controller->total_size);
                }
                
                return true;
            });

        // 处理下载结果
        if (controller->should_cancel) {
            work_data->error_code = -5;
            work_data->result = "下载已取消";
            controller->state = DOWNLOAD_CANCELLED;
        } else if (res && (res->status == 200 || res->status == 206)) {
            struct stat final_stat;
            if (stat(work_data->file_path.c_str(), &final_stat) == 0) {
                work_data->result = "下载成功,大小: " + 
                                   std::to_string(final_stat.st_size) + " 字节";
                work_data->error_code = 0;
                controller->state = DOWNLOAD_IDLE;
            } else {
                work_data->error_code = -2;
                work_data->result = "下载失败:无法获取文件信息";
            }
        } else {
            work_data->error_code = -3;
            work_data->result = "下载失败:服务器响应异常";
        }
        
    } catch (const std::exception& e) {
        work_data->error_code = -4;
        work_data->result = "下载异常: " + std::string(e.what());
    }
}

// ========== 异步文件下载 - 完成回调 ==========
static void DownloadFileComplete(napi_env env, napi_status status, void* data) {
    AsyncWorkData* work_data = static_cast<AsyncWorkData*>(data);
    
    napi_value result;
    if (work_data->error_code == 0) {
        napi_create_string_utf8(env, work_data->result.c_str(), NAPI_AUTO_LENGTH, &result);
        napi_resolve_deferred(env, work_data->deferred, result);
    } else {
        napi_value error_msg;
        napi_create_string_utf8(env, work_data->result.c_str(), NAPI_AUTO_LENGTH, &error_msg);
        napi_reject_deferred(env, work_data->deferred, error_msg);
    }
    
    // 释放线程安全函数
    if (work_data->tsfn != nullptr) {
        napi_release_threadsafe_function(work_data->tsfn, napi_tsfn_release);
    }
    
    // 如果下载完成或取消,从全局映射中移除控制器
    if (work_data->error_code == 0 || work_data->error_code == -5) {
        std::lock_guard<std::mutex> lock(g_controllers_mutex);
        g_download_controllers.erase(work_data->download_id);
    }
    
    napi_delete_async_work(env, work_data->work);
    delete work_data;
}

// ========== 异步下载接口(带下载ID) ==========
static napi_value DownloadFile(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value args[4] = {nullptr};
    char download_id[256] = {0};
    char url[1024] = {0};
    char file_path[1024] = {0};
    size_t id_len = 0, url_len = 0, file_path_len = 0;

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    
    if (argc < 3) {
        napi_throw_error(env, nullptr, "DownloadFile需要downloadId、URL和文件路径参数");
        return nullptr;
    }

    napi_get_value_string_utf8(env, args[0], download_id, sizeof(download_id) - 1, &id_len);
    napi_get_value_string_utf8(env, args[1], url, sizeof(url) - 1, &url_len);
    napi_get_value_string_utf8(env, args[2], file_path, sizeof(file_path) - 1, &file_path_len);

    // 创建或获取下载控制器
    std::shared_ptr<DownloadController> controller;
    {
        std::lock_guard<std::mutex> lock(g_controllers_mutex);
        auto it = g_download_controllers.find(download_id);
        if (it != g_download_controllers.end()) {
            // 如果已存在相同ID的下载,检查状态
            if (it->second->state == DOWNLOAD_RUNNING) {
                napi_throw_error(env, nullptr, "该下载ID已在运行中");
                return nullptr;
            }
            controller = it->second;
            controller->should_cancel = false;
        } else {
            controller = std::make_shared<DownloadController>(download_id, file_path);
            g_download_controllers[download_id] = controller;
        }
    }

    napi_value promise;
    napi_deferred deferred;
    napi_create_promise(env, &deferred, &promise);
    
    AsyncWorkData* work_data = new AsyncWorkData();
    work_data->deferred = deferred;
    work_data->download_id = download_id;
    work_data->url = url;
    work_data->file_path = file_path;
    work_data->env = env;
    work_data->error_code = 0;
    work_data->tsfn = nullptr;
    work_data->controller = controller;
    
    // 如果提供了进度回调函数
    if (argc >= 4) {
        napi_valuetype callback_type;
        napi_typeof(env, args[3], &callback_type);
        
        if (callback_type == napi_function) {
            napi_value async_resource_name;
            napi_create_string_utf8(env, "DownloadProgress", NAPI_AUTO_LENGTH, &async_resource_name);
            
            napi_create_threadsafe_function(
                env,
                args[3],
                nullptr,
                async_resource_name,
                0,
                1,
                nullptr,
                nullptr,
                nullptr,
                CallJsProgressCallback,
                &work_data->tsfn
            );
        }
    }
    
    napi_value work_name;
    napi_create_string_utf8(env, "DownloadFile", NAPI_AUTO_LENGTH, &work_name);
    
    napi_create_async_work(env, nullptr, work_name,
        DownloadFileExecute, DownloadFileComplete,
        work_data, &work_data->work);
    
    napi_queue_async_work(env, work_data->work);
    
    return promise;
}

// ========== 暂停下载 ==========
static napi_value PauseDownload(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    char download_id[256] = {0};
    size_t id_len = 0;

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    
    if (argc < 1) {
        napi_throw_error(env, nullptr, "PauseDownload需要downloadId参数");
        return nullptr;
    }

    napi_get_value_string_utf8(env, args[0], download_id, sizeof(download_id) - 1, &id_len);
    
    napi_value result;
    std::lock_guard<std::mutex> lock(g_controllers_mutex);
    auto it = g_download_controllers.find(download_id);
    if (it != g_download_controllers.end()) {
        if (it->second->state == DOWNLOAD_RUNNING) {
            it->second->state = DOWNLOAD_PAUSED;
            OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, "下载已暂停: %{public}s", download_id);
            napi_get_boolean(env, true, &result);
        } else {
            OH_LOG_Print(LOG_APP, LOG_WARN, 0, LOG_TAG, "下载未在运行中: %{public}s", download_id);
            napi_get_boolean(env, false, &result);
        }
    } else {
        OH_LOG_Print(LOG_APP, LOG_WARN, 0, LOG_TAG, "未找到下载ID: %{public}s", download_id);
        napi_get_boolean(env, false, &result);
    }
    
    return result;
}

// ========== 继续下载 ==========
static napi_value ResumeDownload(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    char download_id[256] = {0};
    size_t id_len = 0;

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    
    if (argc < 1) {
        napi_throw_error(env, nullptr, "ResumeDownload需要downloadId参数");
        return nullptr;
    }

    napi_get_value_string_utf8(env, args[0], download_id, sizeof(download_id) - 1, &id_len);
    
    napi_value result;
    std::lock_guard<std::mutex> lock(g_controllers_mutex);
    auto it = g_download_controllers.find(download_id);
    if (it != g_download_controllers.end()) {
        if (it->second->state == DOWNLOAD_PAUSED) {
            it->second->state = DOWNLOAD_RUNNING;
            OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, "下载已继续: %{public}s", download_id);
            napi_get_boolean(env, true, &result);
        } else {
            OH_LOG_Print(LOG_APP, LOG_WARN, 0, LOG_TAG, "下载未处于暂停状态: %{public}s", download_id);
            napi_get_boolean(env, false, &result);
        }
    } else {
        OH_LOG_Print(LOG_APP, LOG_WARN, 0, LOG_TAG, "未找到下载ID: %{public}s", download_id);
        napi_get_boolean(env, false, &result);
    }
    
    return result;
}

// ========== 取消下载 ==========
static napi_value CancelDownload(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    char download_id[256] = {0};
    size_t id_len = 0;

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    
    if (argc < 1) {
        napi_throw_error(env, nullptr, "CancelDownload需要downloadId参数");
        return nullptr;
    }

    napi_get_value_string_utf8(env, args[0], download_id, sizeof(download_id) - 1, &id_len);
    
    napi_value result;
    std::lock_guard<std::mutex> lock(g_controllers_mutex);
    auto it = g_download_controllers.find(download_id);
    if (it != g_download_controllers.end()) {
        it->second->should_cancel = true;
        it->second->state = DOWNLOAD_CANCELLED;
        OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, "下载已取消: %{public}s", download_id);
        napi_get_boolean(env, true, &result);
    } else {
        OH_LOG_Print(LOG_APP, LOG_WARN, 0, LOG_TAG, "未找到下载ID: %{public}s", download_id);
        napi_get_boolean(env, false, &result);
    }
    
    return result;
}

// ========== 清除已完成/取消的下载记录 ==========
static napi_value ClearDownload(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    char download_id[256] = {0};
    size_t id_len = 0;

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    
    if (argc < 1) {
        napi_throw_error(env, nullptr, "ClearDownload需要downloadId参数");
        return nullptr;
    }

    napi_get_value_string_utf8(env, args[0], download_id, sizeof(download_id) - 1, &id_len);
    
    napi_value result;
    std::lock_guard<std::mutex> lock(g_controllers_mutex);
    auto it = g_download_controllers.find(download_id);
    if (it != g_download_controllers.end()) {
        // 只有在非运行状态下才能清除
        if (it->second->state != DOWNLOAD_RUNNING) {
            g_download_controllers.erase(it);
            OH_LOG_Print(LOG_APP, LOG_INFO, 0, LOG_TAG, "下载记录已清除: %{public}s", download_id);
            napi_get_boolean(env, true, &result);
        } else {
            OH_LOG_Print(LOG_APP, LOG_WARN, 0, LOG_TAG, "下载正在运行中,无法清除: %{public}s", download_id);
            napi_get_boolean(env, false, &result);
        }
    } else {
        OH_LOG_Print(LOG_APP, LOG_WARN, 0, LOG_TAG, "未找到下载ID: %{public}s", download_id);
        napi_get_boolean(env, false, &result);
    }
    
    return result;
}

// ========== 获取下载状态 ==========
static napi_value GetDownloadStatus(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    char download_id[256] = {0};
    size_t id_len = 0;

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    
    if (argc < 1) {
        napi_throw_error(env, nullptr, "GetDownloadStatus需要downloadId参数");
        return nullptr;
    }

    napi_get_value_string_utf8(env, args[0], download_id, sizeof(download_id) - 1, &id_len);
    
    napi_value status_obj;
    napi_create_object(env, &status_obj);
    
    std::lock_guard<std::mutex> lock(g_controllers_mutex);
    auto it = g_download_controllers.find(download_id);
    if (it != g_download_controllers.end()) {
        auto controller = it->second;
        
        napi_value state, downloaded, total;
        napi_create_int32(env, static_cast<int32_t>(controller->state.load()), &state);
        napi_create_int64(env, controller->downloaded_size, &downloaded);
        napi_create_int64(env, controller->total_size, &total);
        
        napi_set_named_property(env, status_obj, "state", state);
        napi_set_named_property(env, status_obj, "downloaded", downloaded);
        napi_set_named_property(env, status_obj, "total", total);
        
        napi_value exists;
        napi_get_boolean(env, true, &exists);
        napi_set_named_property(env, status_obj, "exists", exists);
    } else {
        napi_value exists;
        napi_get_boolean(env, false, &exists);
        napi_set_named_property(env, status_obj, "exists", exists);
    }
    
    return status_obj;
}

// ========== Add函数保持不变 ==========
static napi_value Add(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);

    if (argc < 2) {
        napi_throw_error(env, nullptr, "Add需要两个数字参数");
        return nullptr;
    }

    double value0, value1;
    napi_get_value_double(env, args[0], &value0);
    napi_get_value_double(env, args[1], &value1);

    napi_value sum;
    napi_create_double(env, value0 + value1, &sum);
    return sum;
}

// ========== 模块初始化 ==========
EXTERN_C_START
static napi_value Init(napi_env env, napi_value exports) {
    napi_property_descriptor desc[] = {
        {"add", nullptr, Add, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"httpGetString", nullptr, HttpGetString, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"downloadFile", nullptr, DownloadFile, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"pauseDownload", nullptr, PauseDownload, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"resumeDownload", nullptr, ResumeDownload, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"cancelDownload", nullptr, CancelDownload, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"clearDownload", nullptr, ClearDownload, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"getDownloadStatus", nullptr, GetDownloadStatus, nullptr, nullptr, nullptr, napi_default, nullptr}
    };
    napi_define_properties(env, exports, sizeof(desc) / sizeof(desc[0]), desc);
    return exports;
}
EXTERN_C_END

static napi_module demoModule = {
    .nm_version = 1,
    .nm_flags = 0,
    .nm_filename = nullptr,
    .nm_register_func = Init,
    .nm_modname = "entry",
    .nm_priv = ((void*)0),
    .reserved = {0},
};

extern "C" __attribute__((constructor)) void RegisterEntryModule(void) {
    napi_module_register(&demoModule);
}