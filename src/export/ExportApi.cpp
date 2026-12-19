#include "ExportInternal.h"
#include "InternalAccess.h"
#include "ewhm/ewhm.h"
#include <string>

namespace {
void LogFailure(const ewhm::ModelAsset& asset, const std::string& msg)
{
    const ewhm::EngineConfig& cfg = InternalAccess::GetConfig(asset);
    if (cfg.onLog) cfg.onLog(ewhm::LogLevel::Error, msg.c_str());
}
}

ewhm::Result ewhm::ExportMqo(const ModelAsset& asset, const char* path)
{
    Result result;
    if (!path || !*path) {
        result.ok = false;
        result.message = "Invalid export path";
    } else if (CModel* model = InternalAccess::GetModel(asset)) {
        ModelExportContext ctx(*model);
        std::string err;
        if (!ctx.ExportMqo(path, &err)) {
            result.ok = false;
            result.message = err.empty() ? "MQO export failed" : err;
        }
    } else {
        result.ok = false;
        result.message = "Invalid model asset";
    }
    if (!result.ok) LogFailure(asset, result.message);
    return result;
}

ewhm::Result ewhm::ExportX(const ModelAsset& asset, const char* path, MotionSet motionSet)
{
    Result result;
    if (!path || !*path) {
        result.ok = false;
        result.message = "Invalid export path";
    } else if (CModel* model = InternalAccess::GetModel(asset)) {
        ModelExportContext ctx(*model);
        std::string err;
        if (!ctx.ExportX(motionSet, path, &err)) {
            result.ok = false;
            result.message = err.empty() ? "X export failed" : err;
        }
    } else {
        result.ok = false;
        result.message = "Invalid model asset";
    }
    if (!result.ok) LogFailure(asset, result.message);
    return result;
}

ewhm::Result ewhm::ExportFbx(const ModelAsset& asset, const char* path, const FbxExportOptions& opt)
{
    Result result;
    if (!path || !*path) {
        result.ok = false;
        result.message = "Invalid export path";
    } else if (CModel* model = InternalAccess::GetModel(asset)) {
        std::string err;
        if (!ExportFbxModel(*model, path, opt, &err)) {
            result.ok = false;
            result.message = err.empty() ? "FBX export failed" : err;
        }
    } else {
        result.ok = false;
        result.message = "Invalid model asset";
    }
    if (!result.ok) LogFailure(asset, result.message);
    return result;
}
