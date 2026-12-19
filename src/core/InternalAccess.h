#pragma once
#include "ewhm/ewhm.h"

// Export ライブラリ (ExportApi.cpp) が ModelAsset の内部モデルへアクセスするための内部アクセサ。
// アプリ側からは使用しない（公開 API のみを使う）。
class CModel;

struct InternalAccess {
	static CModel* GetModel( const ewhm::ModelAsset& asset );
	static const ewhm::EngineConfig& GetConfig( const ewhm::ModelAsset& asset );
};
