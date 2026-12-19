#pragma once
#include "ewhm/ewhm.h"

// アプリの旧 Export 経路（SaveFile / FbxExport）用の過渡的内部アクセサ。
// フェーズ3で Export API に置き換えるまでの間、ModelAsset の内部モデルへアクセスする。
class CModel;

struct InternalAccess {
	static CModel* GetModel( const ewhm::ModelAsset& asset );
	static const ewhm::EngineConfig& GetConfig( const ewhm::ModelAsset& asset );
};
