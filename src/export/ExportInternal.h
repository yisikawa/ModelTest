#pragma once
#include <cstdio>
#include <string>
#include "ewhm/ewhm.h"
#include "Model.h"

// Export 内部で共通に使う小さなヘルパー群。
// 旧 SaveFile.cpp の Trim / strrstr / strcpynosp は Core 側 (Model_Common.cpp) に同名の
// 外部シンボルが存在するため、リンク衝突を避けるべく名前空間へ隔離している。
namespace ExportUtil {
	int Trim( char* s );
	char* strrstr( const char* string, const char* pattern );	// 検索対象文字列を指定する文字列で検索する
	char* strcpynosp( char* string1, char* string2 );			// 空白を除いて文字列をコピーする

	// path に拡張子 ext が含まれていなければ付加する（旧 saveMQO / saveX と同様の判定）
	std::string EnsureExtension( const std::string& path, const char* ext );
	// path から最初の ext 以降を取り除く（拡張子除去済みのベース）
	std::string StripExtension( const std::string& path, const char* ext );
	// パス末尾のファイル名部分（ディレクトリ区切り '\\' '/' の後ろ）
	std::string FileTitle( const std::string& path );
	// パスのディレクトリ部分（末尾の区切り文字を含む。区切りが無ければ空）
	std::string DirectoryPart( const std::string& path );
}

// 旧 SaveFile.cpp の CModel メンバ関数群を置き換える内部エクスポーター。
// CModel / CMesh / CBone / CMotionElement の protected メンバへは Model.h の friend 宣言でアクセスする。
class ModelExportContext {
public:
	explicit ModelExportContext( CModel& model );
	bool ExportMqo( const char* path, std::string* error );
	bool ExportX( ewhm::MotionSet set, const char* path, std::string* error );

	// FbxExport.cpp から参照される頂点結合・集計ヘルパー
	void OptimizeVertices( bool enable );
	int totalVertex( void );
	int totalFace( void );
	int countBone2Ver( int boneNo );

	// X 出力ヘルパー
	bool outputConvMatrix( FILE* fd, D3DXMATRIX* iMatrix );
	bool outputMatrix( FILE* fd, D3DXMATRIX* iMatrix );
	bool outputMatrixSub( FILE* fd, D3DXMATRIX* iMatrix );
	bool outputMeshX( const std::string& FPath, const std::string& FName, FILE* fd );
	bool outputMultiMeshX( const std::string& FPath, const std::string& FName, FILE* fd );
	bool outputVertex( FILE* fd );
	bool outputFace( FILE* fd );
	bool outputNormal( FILE* fd );
	bool outputNormalFace( FILE* fd );
	bool outputTexCoord( FILE* fd );
	bool outputVerDup( FILE* fd );
	bool outputMaterialList( const std::string& FPath, const std::string& FName, FILE* fd );
	bool outputMaterial( const std::string& FPath, const std::string& FName, FILE* fd );
	bool outputSkinX( FILE* fd );
	bool outputSkinWeights( FILE* fd, int boneNo );
	bool outputFrameX( FILE* fd );
	int  outputFrameXsub( FILE* fd, int boneNo );
	bool outputAnimationSet( FILE* fd, const char* nameMotion, CMotionElement* motionArray );
	bool outputAnimationX( FILE* fd, int boneNo, CMotionElement* motionArray );
	bool outputBone2VerNo( FILE* fd, int boneNo );
	bool outputBone2VerWeight( FILE* fd, int boneNo );

	// MQO 出力ヘルパー
	bool outputTex( const std::string& FPath, const std::string& FName, FILE* fd );
	int  countParts( int partsNo );
	bool outputMesh( FILE* fd );
	bool outputVerFace( FILE* fd, int partsNo, int type );

private:
	CModel& m_model;
};

// CPUTextureData を PNG として保存する。
// None や画素なしは出力対象なしとして true を返す。Decompress / WIC 保存失敗時は false。
bool SaveTextureToPNG( const char* path, const CPUTextureData& tex );

// FbxExport.cpp で ModelFbxExporter を構築して FBX を出力する（FBX SDK 依存を FbxExport.cpp に閉じる）
bool ExportFbxModel( CModel& model, const char* path, const ewhm::FbxExportOptions& opt, std::string* error );
