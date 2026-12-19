
#pragma once

//======================================================================
// INCLUDE
//======================================================================
#include <commctrl.h>
#include "ewhm/DxMath.h"

//======================================================================
// ライトデータ（D3DLIGHT9 の代替）
//======================================================================
struct LIGHTDATA {
    struct COLOR { float r, g, b, a; } Diffuse, Ambient, Specular;
    D3DXVECTOR3 Direction;
};

//======================================================================
// グローバル（Render.cpp で定義、他のファイルから参照）
//======================================================================
extern D3DXMATRIX  g_mView;
extern D3DXMATRIX  g_mProjection;
extern LIGHTDATA   g_mLight;
extern D3DXVECTOR3 g_mAt;
extern D3DXVECTOR3 g_mUp;
extern D3DXVECTOR3 g_mEye;
extern D3DXVECTOR3 g_mEyebase;
extern D3DXMATRIX  g_mViewLight;
extern D3DXMATRIX  g_mProjLight;
extern float       g_mLightDist;
extern D3DXVECTOR3 g_mLightPosition;

//======================================================================
// アニメーション再生状態（Render.cpp で定義）
//======================================================================
extern bool  g_mAnimPlaying;
extern float g_mAnimStep;

//======================================================================
// PROTOTYPE
//======================================================================
bool    InitRender( void );
void    UnInitRender( void );
void    Rendering( void );
bool    Create3DSpace( void );
void    UpdateProjection( void );
bool    SaveOrthographicViews( const char* outDir );
class   CModel;
CModel* GetActiveModel();

struct ID3D11RasterizerState;
ID3D11RasterizerState* GetRasterizerNormal( void );
ID3D11RasterizerState* GetRasterizerFlipped( void );
ID3D11RasterizerState* GetRasterizerFrontCull( void );
ID3D11RasterizerState* GetRasterizerFrontCullFlipped( void );
ID3D11RasterizerState* GetRasterizerDoubleSided( void );
ID3D11RasterizerState* GetRasterizerDoubleSidedFlipped( void );
