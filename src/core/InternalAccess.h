#pragma once
#include "ewhm/ewhm.h"

// Export ライブラリ (ExportApi.cpp) とアプリのレガシー経路 (WinMain の pPC/pNPC 更新等) が
// ModelAsset の内部モデルへアクセスするための内部アクセサ。
class CModel;

struct InternalAccess {
	static CModel* GetModel( const ewhm::ModelAsset& asset );
	static const ewhm::EngineConfig& GetConfig( const ewhm::ModelAsset& asset );
};
