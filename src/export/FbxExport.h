#pragma once

class CModel;

// FBX 形式でモデルを出力する（FBX SDK 依存は FbxExport.cpp に閉じる）
bool SaveFBX( CModel& model, char* FPath, char* FName, bool withAnimation = true );
