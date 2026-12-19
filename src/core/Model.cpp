// INCLUDE
#define _CRT_SECURE_NO_WARNINGS
#include <vector>
#include <sstream>
#include <iostream>
#include <string>
#include <stdio.h>
#include <cfloat>
#include "Dx.h"
#include "Render.h"
#include "Model.h"
#include "PathUtil.h"

template <size_t N>
bool CModel::ResolveDno( char (&out)[N], DWORD dno ) const
{
	return GetFileNameFromDno( out, N, dno, *m_pConfig );
}

//Function
DWORD _GetFileNameFromIDsub(DWORD dwV,DWORD dwID);
BOOL GetFileNameFromDir(LPSTR filename,char *DataName );
DWORD	ConvertStr2Dno( char* DataName );

// DEFINE
#define SAFE_RELEASE(p)		if ( (p) != NULL ) { (p)->Release(); (p) = NULL; }
#define SAFE_DELETES(p)		if ( (p) != NULL ) { delete [] (p); (p) = NULL; }
#define SAFE_DELETE(p)		if ( (p) != NULL ) { delete (p); (p) = NULL; }
#define PAI					(3.1415926535897932384626433832795f)
#define PAI2				(3.1415926535897932384626433832795f*2.0f)

// Model_Common.cpp で定義されている定数・変数の宣言
extern const D3DXMATRIX matrixMirrorX;
extern const D3DXMATRIX matrixMirrorY;
extern const D3DXMATRIX matrixMirrorZ;
extern int g_mBLCnvTbl[9][10];

// 描画コード（Rendering/ShadowRendering、Task 6 で撤去）が参照するグローバル
extern bool      g_mDispToon, g_mDispToon2;
extern bool      g_mDispBackFace;

// Model_Common.cpp で定義されているユーティリティ関数の宣言
extern int Trim(char *s);
extern void convert_texture_path(char *path);

// Model_Common.cpp で定義されている変数・テーブルを extern で参照
extern int			g_mBaseMotionFileNo[];
extern int			g_mMotionBFileNo[];
extern int			g_mmotionBnum[];
extern int			g_msinobiINFO[];
extern int			g_mkatanaINFO[];
extern int			g_mMotionB2FileNo[];
extern int			g_mmotionB2num[];
extern int			g_mMotionEFileNo[];
extern int			g_mmotionEnum;
extern int			g_mMotionAFileNo[];
extern int			g_mmotionAnum;
extern int			g_mMotionBLFileNo[];
extern int			g_mmotionBLnum[];
extern int			g_mMotionBAFileNo[];
extern int			g_mmotionBAnum;
extern int			g_mMotionTuruFileNo[];
extern int			g_mmotionTurunum;

// ewhm::Topology を D3D11 のプリミティブトポロジー値へ変換する
// （TriangleList = 4, TriangleStrip = 5）
static D3D11_PRIMITIVE_TOPOLOGY ToD3D11Topology( ewhm::Topology topology )
{
	return static_cast<D3D11_PRIMITIVE_TOPOLOGY>( topology == ewhm::Topology::TriangleStrip ? 5 : 4 );
}

//------------------------------------------------------------------------------------------//
//																							//
//																							//
//									CModel													//
//																							//
//																							//
//------------------------------------------------------------------------------------------//

//======================================================================
//
//		コンストラクタ
//
//======================================================================
CModel::CModel()
{
	m_nMesh				= 0;
	m_nBone				= 0;
	for( int i=0 ; i<128 ; i++ ) m_Bones[i].InitData();
	for( int i=0 ; i<128 ; i++ ) m_MotionArray[i].InitData();
	m_Meshs.Init();
	m_Materials.Init();
	m_motions.Init();
	for( int i=0 ; i<4 ; i++ ) {
		m_motionSets[i].Init();
		m_motionSetLoaded[i] = false;
	}

	strcpy(m_MotionName,"idl");
	D3DXMatrixIdentity(&m_mRootTransform);

}

//======================================================================
//
//		デストラクタ
//
//======================================================================
CModel::~CModel()
{
	for( int i=0 ; i<128 ; i++ ) m_Bones[i].InitData();
	for( int i=0 ; i<128 ; i++ ) m_MotionArray[i].InitData();
	m_motions.Release();
	for( int i=0 ; i<4 ; i++ ) m_motionSets[i].Release();
	m_Meshs.Release();
	m_Materials.Release();
}

void	CModel::ClearMotion( void )
 {
	for( int i=0 ; i<128 ; i++ ) m_MotionArray[i].InitData();
	m_Time = 0.f;
}

//======================================================================
//
//		データの初期化
//
//======================================================================
void	CModel::InitPartsData(void)
{
	for( int i=0 ; i<128 ; i++ )
		m_Bones[i].InitData();
	m_nMesh = 0;
	m_Meshs.Release();
	m_Materials.Release();
}

//======================================================================
//
//		データの初期化
//
//======================================================================
void	CModel::InitMotionData(void)
{
	for( int i=0 ; i<128 ; i++ ) m_MotionArray[i].InitData();
	m_motions.Release();
}

void CModel::RotateZero( D3DXMATRIX *mat ) {
	mat->_11 = 1.f;mat->_12 = 0.f;mat->_13 = 0.f;
	mat->_21 = 0.f;mat->_22 = 1.f;mat->_23 = 0.f;
	mat->_31 = 0.f;mat->_32 = 0.f;mat->_33 = 1.f;
}

//======================================================================
//
//		ボーンの読み込み
//
//	input
//		char *filename			: 読み込みファイル名（リソース名でも可
//		unsigned long FVF		: メッシュのFVF
//
//	output
//		エラー文字列へのポインタ。
//		正常終了の場合はNULL。
//
//======================================================================
HRESULT CModel::LoadBoneFromFile( char *FileName )
{
	HRESULT hr							= S_OK;
	
	//====================================================
	// ファイルをメモリに取り込む
	//====================================================
	char *pdat=NULL;
	int dwSize;
	D3DXMATRIX Matrix;
	unsigned long	cnt;
	HANDLE hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
		hr = 0;
	} else {
		return -1;
	}
	//====================================================
	// ボーンの読み込み
	//====================================================
	int			type,pos=0,next;
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break; 
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
			case 0x29 : // Bone
				m_nBone =(int)*(short*)(pdat+pos+0x12);
				for( int i=0 ; i<m_nBone ; i++ ) {
					m_Bones[i].LoadBone( pdat+pos+0x14+(i*30));
				}
				for( int i=0 ; i<m_nBone ; i++ ) {
					m_Bones[i].m_pParent = (CBone*)&m_Bones[m_Bones[i].m_mParent];
				}
				break;
		}
		pos+=next;
	}
	// 終了
	delete[] pdat;
	return hr;
}

//======================================================================
//
//		メッシュの読み込み
//
//	input
//		char *filename			: 読み込みファイル名（リソース名でも可
//		unsigned long FVF		: メッシュのFVF
//
//	output
//		エラー文字列へのポインタ。
//		正常終了の場合はNULL。
//
//======================================================================
HRESULT CModel::LoadMeshFromFile( char *FileName, unsigned long FVF,int PartsNo )
{
#pragma pack(push,2)
	typedef struct{
	  char		name[16];			//      名前
	  BYTE		Ver;				//0x00
	  BYTE		nazo;				//0x01
	  WORD		Type;				//0x02 &7f==0モデル 1=クロス
	  WORD		Flip;				//0x04 0==OFF  ON
	} DAT2AH ;
#pragma pack(pop)
	char	path[512];
	DAT2AH	*pHeader;
	HRESULT hr							= S_OK;

	//====================================================
	// ファイルをメモリに取り込む
	//====================================================
	char *pdat=NULL;
	int dwSize;
	unsigned long	cnt;
	strcpy(path, FileName);
	if ( !m_pConfig->meshRedirectPath.empty() ) {
		convert_path( path, sizeof(path), m_pConfig->meshRedirectPath.c_str() );
	}
	HANDLE hFile = CreateFile(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
		hr = 0;
	} else {
		return -1;
	}

	//====================================================
	// メッシュの読み込み
	//====================================================
	int			type,pos=0,next;
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break; 
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
		case 0x2a : //Mesh
			CMesh		*pMesh;
			pHeader = (DAT2AH*)(pdat+pos);
			pMesh = new CMesh;
			pMesh->SetIsPC( m_isPC );
//			pMesh->m_pParent = (CBone*)m_Bones;
			switch( pHeader->name[3] ) {
			case 'h':
				pMesh->SetPartsNo( 1 );break;
			case 'm':
				pMesh->SetPartsNo( 2 );break;
			case 'b':
				pMesh->SetPartsNo( 3 );break;
			case 'g':
				pMesh->SetPartsNo( 4 );break;
			case 'l':
				pMesh->SetPartsNo( 5 );break;
			case 'f':
				pMesh->SetPartsNo( 6 );break;
			default:
				pMesh->SetPartsNo( (short)PartsNo );
			}
			pMesh->LoadMesh( pdat+pos, this, FVF, 0 );
			if( pMesh->m_lpVB1==NULL || pMesh->m_lpVB2==NULL ) {
				SAFE_DELETE( pMesh );
			} else {
				m_Meshs.InsertEnd( pMesh ); m_nMesh++;
			}
			break;
		}
		pos+=next;
	}
	delete[] pdat;
//	return hr;
	pos = 0;
	hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
		hr = 0;
	} else {
		return -1;
	}

	//====================================================
	// メッシュの読み込み
	//====================================================
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break; 
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
		case 0x2a : //Mesh
			CMesh		*pMesh;
			pHeader = (DAT2AH*)(pdat+pos);
			if( pHeader->Flip ) {
				pMesh = new CMesh;
				pMesh->SetIsPC( m_isPC );
//				pMesh->m_pParent = (CBone*)m_Bones;
				switch( pHeader->name[3] ) {
				case 'h':
					pMesh->SetPartsNo( 1 );break;
				case 'm':
					pMesh->SetPartsNo( 2 );break;
				case 'b':
					pMesh->SetPartsNo( 3 );break;
				case 'g':
					pMesh->SetPartsNo( 4 );break;
				case 'l':
					pMesh->SetPartsNo( 5 );break;
				case 'f':
					pMesh->SetPartsNo( 6 );break;
				default:
					pMesh->SetPartsNo( (short)PartsNo );
				}
				pMesh->SetFlipFlag( true );
				pMesh->LoadMesh( pdat+pos, this, FVF, 1 );
				if( pMesh->m_lpVB1==NULL || pMesh->m_lpVB2==NULL ) {
					SAFE_DELETE( pMesh );
				} else {
					m_Meshs.InsertEnd( pMesh ); m_nMesh++;
				}
			}
			break;
		}
		pos+=next;
	} 
	// 終了
	delete[] pdat;
	return hr;
}
//======================================================================
//
//		メッシュインフォの読み込み
//
//	input
//		char *filename			: 読み込みファイル名（リソース名でも可
//		int  Offset				: 先頭からのオフセット
//
//	output
//		値。
//		インフォがない場合は０。
//
//======================================================================
int CModel::LoadInfoFromFile( char *FileName, int Offset )
{
	//====================================================
	// ファイルをメモリに取り込む
	//====================================================
	char *pdat=NULL;
	int dwSize;
	unsigned long	cnt;
	HANDLE hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
	} else {
		return -1;
	}

	//====================================================
	// メッシュの読み込み
	//====================================================
	int			val,type,pos=0,next;
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break; 
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
			case 0x45 : // Info
				val = (int)*(pdat+pos+Offset);
				return val;
		}
		pos+=next;
	}
	delete[] pdat;
	return 0;
}

//======================================================================
//
//		モーションの読み込み
//
//	input
//		char *filename			: 読み込みファイル名（リソース名でも可
//		unsigned long FVF		: メッシュのFVF
//
//	output
//		エラー文字列へのポインタ。
//		正常終了の場合はNULL。
//
//======================================================================
HRESULT CModel::LoadMotionFromFile( char *FileName )
{
	return LoadMotionFromFileTo( FileName, m_motions );
}

//======================================================================
//		モーションの読み込み（出力先リスト指定）
//======================================================================
HRESULT CModel::LoadMotionFromFileTo( char *FileName, CList& dest )
{
	HRESULT hr							= S_OK;

	//====================================================
	// ファイルをメモリに取り込む
	//====================================================
	char *pdat=NULL;
	int dwSize;
	unsigned long	cnt;
	HANDLE hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
		hr = 0;
	} else {
		return -1;
	}

	//====================================================
	// モーションの読み込み
	//====================================================
	int			type,pos=0,next;
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break;
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
			case 0x2b : // Motion
				{
					CMotionFrame *pMotionFrame;
					pMotionFrame = (CMotionFrame*)dest.Top();
					while( pMotionFrame ) {
						CMotionFrame *pNext = (CMotionFrame*)pMotionFrame->Next;
						if( !strncmp(pdat+pos,pMotionFrame->GetMotionName(),4) ) {
							pMotionFrame->InitData();
							dest.Erase(pMotionFrame);
							pMotionFrame->Release();
						}
						pMotionFrame = pNext;
					}
					pMotionFrame = new CMotionFrame;
					pMotionFrame->LoadMotionSet( pdat+pos );
					dest.InsertEnd(pMotionFrame);
				}
				break;
		}
		pos+=next;
	}
	// 終了
	delete[] pdat;
	return hr;
}

//======================================================================
//
//		モーションの3文字検索・設定（一致するものすべて）
//
//	input
//		char *MotionName		: 検索モーション名
//
//	output
//		正常終了の場合はOK。
//
//======================================================================
bool CModel::SetMotion3FromList( int Type, char *MotionName )
{
	bool rc = false;
	CMotionFrame *pMotionFrame = (CMotionFrame*)m_motions.Top();
	while( pMotionFrame ) {
		if( !strncmp(MotionName,pMotionFrame->m_Name,3) ) {
			CMotionElement *pMotionElement = (CMotionElement*)pMotionFrame->m_MotionEList.Top();
			while( pMotionElement ) {
				if( Type == 0 ) 
					m_MotionArray[pMotionElement->GetBoneNo()].CopyMotionElement( pMotionElement );
				else
					m_MotionArray[pMotionElement->GetBoneNo()].AddMotionElement( pMotionElement );					
				pMotionElement = (CMotionElement*)pMotionElement->Next;
			}
			rc = true;
		}
		pMotionFrame = (CMotionFrame*)pMotionFrame->Next;
	}
	return rc;
}

//======================================================================
//
//		モーションの4文字検索・設定（4文字完全一致のみ）
//
//	input
//		char *MotionName		: 検索モーション名
//
//	output
//		正常終了の場合はOK。
//
//======================================================================
bool CModel::SetMotion4FromList( int Type, char *MotionName )
{
	CMotionFrame *pMotionFrame = (CMotionFrame*)m_motions.Top();
	while( pMotionFrame ) {
		if( !strncmp(MotionName,pMotionFrame->m_Name,4) ) {
			CMotionElement *pMotionElement = (CMotionElement*)pMotionFrame->m_MotionEList.Top();
			while( pMotionElement ) {
				if( Type == 0 ) 
					m_MotionArray[pMotionElement->GetBoneNo()].CopyMotionElement( pMotionElement );
				else
					m_MotionArray[pMotionElement->GetBoneNo()].AddMotionElement( pMotionElement );					
				pMotionElement = (CMotionElement*)pMotionElement->Next;
			}
			return true;
		}
		pMotionFrame = (CMotionFrame*)pMotionFrame->Next;
	}
	return false;
}

//======================================================================
//
//		モーション種類別ライブラリ
//
//======================================================================
bool CModel::EnsureMotionSetLoaded( ewhm::MotionSet set )
{
	(void)set;
	return false;
}

bool CModel::ApplyMotionFromSet( ewhm::MotionSet set, const char* motionName, CMotionElement* motionArray )
{
	int idx = (int)set;
	if ( idx < 0 || idx >= 4 || motionArray == NULL ) return false;
	for ( int i = 0; i < 128; i++ ) motionArray[i].InitData();
	if ( motionName == NULL ) return false;
	bool rc = false;
	CMotionFrame *pMotionFrame = (CMotionFrame*)m_motionSets[idx].Top();
	while ( pMotionFrame ) {
		if ( !strncmp(motionName, pMotionFrame->m_Name, 3) ) {
			CMotionElement *pMotionElement = (CMotionElement*)pMotionFrame->m_MotionEList.Top();
			while ( pMotionElement ) {
				int boneNo = pMotionElement->GetBoneNo();
				if ( boneNo >= 0 && boneNo < 128 )
					motionArray[boneNo].CopyMotionElement( pMotionElement );
				pMotionElement = (CMotionElement*)pMotionElement->Next;
			}
			rc = true;
		}
		pMotionFrame = (CMotionFrame*)pMotionFrame->Next;
	}
	return rc;
}

std::vector<std::string> CModel::GetMotionNamesFromSet( ewhm::MotionSet set ) const
{
	std::vector<std::string> names;
	int idx = (int)set;
	if ( idx < 0 || idx >= 4 ) return names;
	const CMotionFrame *pMotionFrame = (const CMotionFrame*)const_cast<CList&>(m_motionSets[idx]).Top();
	while ( pMotionFrame ) {
		const char *n = pMotionFrame->m_Name;
		size_t len = 0;
		while ( len < 3 && n[len] != '\0' ) len++;
		std::string name( n, len );
		bool found = false;
		for ( size_t i = 0; i < names.size(); i++ ) {
			if ( names[i] == name ) { found = true; break; }
		}
		if ( !found ) names.push_back( name );
		pMotionFrame = (const CMotionFrame*)pMotionFrame->Next;
	}
	return names;
}

//======================================================================
//
//		モデルの行列初期化
//
//		全フレームの行列を初期化します。
//
//======================================================================
void CModel::InitTransform( void )
{
	D3DXMatrixIdentity( &m_mRootTransform );

	for( int i=0 ; i<128 ; i++ ) {
		D3DXMatrixIdentity( &m_Bones[i].m_mWorld );
	}
}
//======================================================================
//		モデルの行列更新
//		全フレームの行列を算出します。
//======================================================================
void CModel::InitialTransform(void)
{
	int i;

	for( i=0 ; i<m_nBone ; i++ ) {
		m_Bones[i].m_mWorld = m_Bones[i].m_mTransform;
	}
	for (i = 0; i<m_nBone; i++) {
		if( m_Bones[i].m_pParent ) 
			m_Bones[i].m_mWorld *= ((CBone*)m_Bones[i].m_pParent)->m_mWorld;
	}
	for( i=0 ; i<m_nBone ; i++ ) {
		//m_Bones[i].m_mWorld *= m_mRootTransform;
		D3DXMatrixInverse(&m_Bones[i].m_mInvTrans, 0, &m_Bones[i].m_mWorld);
	}
}


//======================================================================
//		バインドポーズで行列更新（MirrorY適用済み）
//		InitialTransform と同じボーン行列を構築した後、
//		m_mRootTransform（MirrorY）を適用する。
//		bmat = inv(bindPose) * bindPose * MirrorY = MirrorY となり、
//		m_FlipFlag によるラスタライザー選択が正しく機能する。
//======================================================================
void CModel::BindPoseTransform(void)
{
	int i;

	for (i = 0; i < m_nBone; i++)
		m_Bones[i].m_mWorld = m_Bones[i].m_mTransform;
	for (i = 0; i < m_nBone; i++)
		if (m_Bones[i].m_pParent)
			m_Bones[i].m_mWorld *= ((CBone*)m_Bones[i].m_pParent)->m_mWorld;
	for (i = 0; i < m_nBone; i++) {
		D3DXMatrixInverse(&m_Bones[i].m_mInvTrans, 0, &m_Bones[i].m_mWorld);
		m_Bones[i].m_mWorld *= m_mRootTransform;
	}
}


//======================================================================
//		モデルの行列更新
//		全フレームの行列を算出します。
//======================================================================
void CModel::DynamicTransform(void)
{
	int i;

	for (i = 0; i<m_nBone; i++) {
		D3DXMATRIX motion;
		m_MotionArray[i].GetMotionMatrix(m_Time, &m_Bones[i].m_mTransform, &motion);
		m_Bones[i].m_mWorld = m_Bones[i].m_mTransform;
		m_Bones[i].m_mWorld *= motion;
	}
	for (i = 0; i<m_nBone; i++) {
		if (m_Bones[i].m_pParent)
			m_Bones[i].m_mWorld *= ((CBone*)m_Bones[i].m_pParent)->m_mWorld;
	}
	for (i = 0; i<m_nBone; i++) {
		m_Bones[i].m_mWorld *= m_mRootTransform;
	}
}

//======================================================================
//		インスタンスポーズ評価
//		DynamicTransform と同じ計算を、アセットのボーンを変更せずに
//		CModelPoseState へ書き出す。
//======================================================================
void CModel::EvaluatePose( CModelPoseState& st ) const
{
	int i;

	for ( i = 0; i < m_nBone; i++ ) {
		D3DXMATRIX base = m_Bones[i].m_mTransform;
		D3DXMATRIX motion;
		st.m_motionArray[i].GetMotionMatrix( st.m_timeInternal, &base, &motion );
		st.m_boneWorld[i] = base;
		st.m_boneWorld[i] *= motion;
	}
	for ( i = 0; i < m_nBone; i++ ) {
		if ( m_Bones[i].m_pParent ) {
			int pi = m_Bones[i].m_mParent;
			if ( pi >= 0 && pi < m_nBone )
				st.m_boneWorld[i] *= st.m_boneWorld[pi];
		}
	}
	for ( i = 0; i < m_nBone; i++ ) {
		st.m_boneWorld[i] *= m_mRootTransform;
	}
}

//======================================================================
//		バインドポーズ評価
//		InitialTransform() 直後の m_Bones[i].m_mWorld（バインドポーズ）に
//		ルート変換 m_mRootTransform を掛けたものを書き出す。
//======================================================================
void CModel::ComputeBindPose( CModelPoseState& st ) const
{
	for ( int i = 0; i < 128; i++ ) st.m_motionArray[i].InitData();
	for ( int i = 0; i < m_nBone; i++ ) {
		st.m_boneWorld[i] = m_Bones[i].m_mWorld * m_mRootTransform;
	}
	for ( int i = m_nBone; i < 128; i++ ) {
		D3DXMatrixIdentity( &st.m_boneWorld[i] );
	}
}


//======================================================================
//
//		ボーンワールドAABB算出
//
//		DynamicTransform() 適用後のボーンワールド位置を包含する
//		AABBを返します。シャドウ視錐台のフィットに使用します。
//		頂点はGPUスキニングのためCPU側に無く、ボーン位置で代用します
//		（骨から離れた頂点分は呼び出し側でパディングを加えること）。
//
//	output
//		true: vMin/vMax 有効	false: ボーンなし
//
//======================================================================
bool CModel::GetBoneWorldAABB( D3DXVECTOR3 &vMin, D3DXVECTOR3 &vMax )
{
	if ( m_nBone <= 0 ) return false;

	vMin = D3DXVECTOR3(  FLT_MAX,  FLT_MAX,  FLT_MAX );
	vMax = D3DXVECTOR3( -FLT_MAX, -FLT_MAX, -FLT_MAX );
	for ( int i = 0; i < m_nBone; i++ ) {
		const D3DXMATRIX &m = m_Bones[i].m_mWorld;
		vMin.x = vMin.x < m._41 ? vMin.x : m._41;
		vMin.y = vMin.y < m._42 ? vMin.y : m._42;
		vMin.z = vMin.z < m._43 ? vMin.z : m._43;
		vMax.x = vMax.x > m._41 ? vMax.x : m._41;
		vMax.y = vMax.y > m._42 ? vMax.y : m._42;
		vMax.z = vMax.z > m._43 ? vMax.z : m._43;
	}
	return true;
}


//======================================================================
//
//		フレームの最大時間を算出
//
//		全フレームの行列を算出します。
//
//======================================================================
float CModel::MaxMotionTime( void )
{
	float Time,MaxTime = 0.f;

	for( int i=0 ; i<m_nBone ; i++ ) {
		Time = m_MotionArray[i].GetFinalTime();
		MaxTime = MaxTime > Time ? MaxTime : Time;
	}
	return MaxTime;
}

//======================================================================
//
//		レンダリング
//
//		モデルデータを親子関係を含めてレンダリングします。
//
//	output
//		レンダリングしたポリゴン数
//
//======================================================================
unsigned long CModel::Rendering( void )
{
	unsigned long count = 0;
	auto *pCtx = GetContext();

	// ---- CBPerFrame アップロード ----
	{
		D3D11_MAPPED_SUBRESOURCE msr = {};
		if ( SUCCEEDED( pCtx->Map( GetCBPerFrame(), 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
			CBPerFrame *pF    = (CBPerFrame*)msr.pData;
			pF->matView       = g_mView;
			pF->matProj       = g_mProjection;
			pF->lightDir      = XMFLOAT4( g_mLight.Direction.x, g_mLight.Direction.y, g_mLight.Direction.z, 0.f );
			pF->lightDiffuse  = XMFLOAT4( g_mLight.Diffuse.r,   g_mLight.Diffuse.g,   g_mLight.Diffuse.b,   g_mLight.Diffuse.a );
			pF->lightAmbient  = XMFLOAT4( g_mLight.Ambient.r,   g_mLight.Ambient.g,   g_mLight.Ambient.b,   g_mLight.Ambient.a );
			pF->lightSpecular = XMFLOAT4( g_mLight.Specular.r,  g_mLight.Specular.g,  g_mLight.Specular.b,  g_mLight.Specular.a );
			pF->eyePos        = XMFLOAT4( g_mEye.x,             g_mEye.y,             g_mEye.z,             1.f );
			pF->matLightView  = *(XMFLOAT4X4*)&g_mViewLight;
			pF->matLightProj  = *(XMFLOAT4X4*)&g_mProjLight;
			pCtx->Unmap( GetCBPerFrame(), 0 );
		}
	}
	ID3D11Buffer *pCBF = GetCBPerFrame();
	pCtx->VSSetConstantBuffers( 0, 1, &pCBF );
	pCtx->PSSetConstantBuffers( 0, 1, &pCBF );

	// ---- 固定シェーダー設定 ----
	pCtx->VSSetShader( GetVertexShader(), nullptr, 0 );
	pCtx->PSSetShader( g_mDispToon ? GetPixelShaderToon() : GetPixelShader(), nullptr, 0 );
	pCtx->IASetInputLayout( GetInputLayout() );
	ID3D11SamplerState *pSmp = GetLinearSampler();
	pCtx->PSSetSamplers( 0, 1, &pSmp );
	ID3D11ShaderResourceView *pRamp = GetToonRampSRV();
	pCtx->PSSetShaderResources( 2, 1, &pRamp );
	ID3D11SamplerState *pClampSmp = GetClampSampler();
	pCtx->PSSetSamplers( 2, 1, &pClampSmp );

	CMesh *pMesh = (CMesh*)m_Meshs.Top();
	while ( pMesh != NULL )
	{
		int DispCheck = pMesh->GetDispCheck();

		// ---- CBPerObject: ボーン行列をアップロード ----
		{
			D3D11_MAPPED_SUBRESOURCE msr = {};
			if ( SUCCEEDED( pCtx->Map( GetCBPerObject(), 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
				CBPerObject *pO = (CBPerObject*)msr.pData;
				D3DXMatrixIdentity( (D3DXMATRIX*)&pO->matWorld );
				for ( int i = 0; i < (int)pMesh->m_mBoneNum; i++ ) {
					int g = pMesh->m_pBoneTbl[i];
					D3DXMATRIX bmat = m_Bones[g].m_mInvTrans * m_Bones[g].m_mWorld;
					pO->boneMatrices[i] = *(XMFLOAT4X4*)&bmat;
				}
				pCtx->Unmap( GetCBPerObject(), 0 );
			}
		}
		ID3D11Buffer *pCBO = GetCBPerObject();
		pCtx->VSSetConstantBuffers( 1, 1, &pCBO );

		// ---- カリング方向（ミラーメッシュは反転、両面表示時はCULL_NONE） ----
		if ( g_mDispBackFace ) {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerDoubleSidedFlipped() : GetRasterizerDoubleSided() );
		} else {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFlipped() : GetRasterizerNormal() );
		}
		// ---- IA バインド (VB1 = bone1, VB2 = bone2) ----
		UINT strides[2] = { sizeof(CUSTOMVERTEX), sizeof(CUSTOMVERTEX) };
		UINT offsets[2] = { 0, 0 };
		ID3D11Buffer* vbs[2] = { pMesh->m_lpVB1, pMesh->m_lpVB2 };
		pCtx->IASetVertexBuffers( 0, 2, vbs, strides, offsets );
		pCtx->IASetIndexBuffer( pMesh->m_lpIB, DXGI_FORMAT_R16_UINT, 0 );

		CStream *pStream = (CStream*)pMesh->m_Streams.Top();
		while ( pStream != NULL ) {
			int DispLevel = pStream->GetDispLevel();
			if ( IsPC() && DispLevel != 0 && DispLevel < DispCheck ) {
				pStream = (CStream*)pStream->Next;
				continue;
			}
			pCtx->IASetPrimitiveTopology( ToD3D11Topology( pStream->m_PrimitiveType ) );

			CMaterial *pMat = pStream->m_pMaterial;
			ID3D11ShaderResourceView *pSRV = pMat ? pMat->GetTexture() : nullptr;
			pCtx->PSSetShaderResources( 0, 1, &pSRV );

			UINT indexCount = ( pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip )
				? pStream->GetFaceCount() + 2
				: pStream->GetFaceCount() * 3;
			pCtx->DrawIndexed( indexCount, (UINT)pStream->GetIndexStart(), 0 );

			pStream = (CStream*)pStream->Next;
		}

		// ---- 輪郭線パス(背面法): 押し出しVS + 前面カリングで背面のみ描画 ----
		if ( g_mDispToon2 ) {
			pCtx->VSSetShader( GetVertexShaderOutline(), nullptr, 0 );
			pCtx->PSSetShader( GetPixelShaderOutline(),  nullptr, 0 );
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFrontCullFlipped() : GetRasterizerFrontCull() );

			pStream = (CStream*)pMesh->m_Streams.Top();
			while ( pStream != NULL ) {
				int DispLevel = pStream->GetDispLevel();
				if ( IsPC() && DispLevel != 0 && DispLevel < DispCheck ) {
					pStream = (CStream*)pStream->Next;
					continue;
				}
				pCtx->IASetPrimitiveTopology( ToD3D11Topology( pStream->m_PrimitiveType ) );
				CMaterial *pMat = pStream->m_pMaterial;
				ID3D11ShaderResourceView *pSRV = pMat ? pMat->GetTexture() : nullptr;
				pCtx->PSSetShaderResources( 0, 1, &pSRV );
				UINT indexCount = ( pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip )
					? pStream->GetFaceCount() + 2
					: pStream->GetFaceCount() * 3;
				pCtx->DrawIndexed( indexCount, (UINT)pStream->GetIndexStart(), 0 );
				pStream = (CStream*)pStream->Next;
			}
			// 通常シェーダーへ復帰(RSは次メッシュ先頭で再設定される)
			pCtx->VSSetShader( GetVertexShader(), nullptr, 0 );
			pCtx->PSSetShader( g_mDispToon ? GetPixelShaderToon() : GetPixelShader(), nullptr, 0 );
		}
		count += pMesh->m_NumFaces;
		pMesh = (CMesh*)pMesh->Next;
	}
	return count;
}

//======================================================================
//
//		シャドウパス レンダリング
//
//		シャドウVSのみでスキニング済み深度をシャドウマップに書き込む
//======================================================================
void CModel::ShadowRendering( void )
{
	auto *pCtx = GetContext();

	// ---- CBPerFrame アップロード（shadow_vs.hlsl がmatLightView/Projを参照） ----
	{
		D3D11_MAPPED_SUBRESOURCE msr = {};
		if ( SUCCEEDED( pCtx->Map( GetCBPerFrame(), 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
			CBPerFrame *pF    = (CBPerFrame*)msr.pData;
			pF->matView       = g_mView;
			pF->matProj       = g_mProjection;
			pF->lightDir      = XMFLOAT4( g_mLight.Direction.x, g_mLight.Direction.y, g_mLight.Direction.z, 0.f );
			pF->lightDiffuse  = XMFLOAT4( g_mLight.Diffuse.r,   g_mLight.Diffuse.g,   g_mLight.Diffuse.b,   g_mLight.Diffuse.a );
			pF->lightAmbient  = XMFLOAT4( g_mLight.Ambient.r,   g_mLight.Ambient.g,   g_mLight.Ambient.b,   g_mLight.Ambient.a );
			pF->lightSpecular = XMFLOAT4( g_mLight.Specular.r,  g_mLight.Specular.g,  g_mLight.Specular.b,  g_mLight.Specular.a );
			pF->eyePos        = XMFLOAT4( g_mEye.x,             g_mEye.y,             g_mEye.z,             1.f );
			pF->matLightView  = *(XMFLOAT4X4*)&g_mViewLight;
			pF->matLightProj  = *(XMFLOAT4X4*)&g_mProjLight;
			pCtx->Unmap( GetCBPerFrame(), 0 );
		}
	}
	ID3D11Buffer *pCBF = GetCBPerFrame();
	pCtx->VSSetConstantBuffers( 0, 1, &pCBF );

	pCtx->VSSetShader( GetShadowVS(), nullptr, 0 );
	pCtx->PSSetShader( nullptr, nullptr, 0 );
	pCtx->IASetInputLayout( GetInputLayout() );

	CMesh *pMesh = (CMesh*)m_Meshs.Top();
	while ( pMesh != NULL )
	{
		// ---- CBPerObject: ボーン行列をアップロード ----
		{
			D3D11_MAPPED_SUBRESOURCE msr = {};
			if ( SUCCEEDED( pCtx->Map( GetCBPerObject(), 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
				CBPerObject *pO = (CBPerObject*)msr.pData;
				D3DXMatrixIdentity( (D3DXMATRIX*)&pO->matWorld );
				for ( int i = 0; i < (int)pMesh->m_mBoneNum; i++ ) {
					int g = pMesh->m_pBoneTbl[i];
					D3DXMATRIX bmat = m_Bones[g].m_mInvTrans * m_Bones[g].m_mWorld;
					pO->boneMatrices[i] = *(XMFLOAT4X4*)&bmat;
				}
				pCtx->Unmap( GetCBPerObject(), 0 );
			}
		}
		ID3D11Buffer *pCBO = GetCBPerObject();
		pCtx->VSSetConstantBuffers( 1, 1, &pCBO );

		// ---- カリング方向（ミラーメッシュは反転、両面表示時はCULL_NONE） ----
		if ( g_mDispBackFace ) {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerDoubleSidedFlipped() : GetRasterizerDoubleSided() );
		} else {
			pCtx->RSSetState( pMesh->m_FlipFlag ? GetRasterizerFlipped() : GetRasterizerNormal() );
		}

		UINT strides[2] = { sizeof(CUSTOMVERTEX), sizeof(CUSTOMVERTEX) };
		UINT offsets[2] = { 0, 0 };
		ID3D11Buffer* vbs[2] = { pMesh->m_lpVB1, pMesh->m_lpVB2 };
		pCtx->IASetVertexBuffers( 0, 2, vbs, strides, offsets );
		pCtx->IASetIndexBuffer( pMesh->m_lpIB, DXGI_FORMAT_R16_UINT, 0 );

		CStream *pStream = (CStream*)pMesh->m_Streams.Top();
		while ( pStream != NULL ) {
			int DispLevel = pStream->GetDispLevel();
			if ( IsPC() && DispLevel != 0 && DispLevel < pMesh->GetDispCheck() ) {
				pStream = (CStream*)pStream->Next;
				continue;
			}
			pCtx->IASetPrimitiveTopology( ToD3D11Topology( pStream->m_PrimitiveType ) );
			UINT indexCount = ( pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip )
				? pStream->GetFaceCount() + 2
				: pStream->GetFaceCount() * 3;
			pCtx->DrawIndexed( indexCount, (UINT)pStream->GetIndexStart(), 0 );
			pStream = (CStream*)pStream->Next;
		}
		pMesh = (CMesh*)pMesh->Next;
	}
}



bool CModel::ConvertMesh(void) {

	CMesh *pMesh = (CMesh*)m_Meshs.Top();
	while (pMesh != NULL)
	{
		int				indx;
		D3DXVECTOR4		pos, p1, p2;
		D3DXVECTOR3		norm, n1, n2;
		D3DXMATRIX		mat;
		CUSTOMVERTEX	*pV1 = pMesh->m_pCPUVertices;
		CUSTOMVERTEX	*pV2 = pMesh->m_pCPUVertices2;
		D3DXMatrixIdentity(&mat);
		for (unsigned int i = 0; i < pMesh->m_NumVertices; i++, pV1++, pV2++) {
			indx = pV1->indx; if (indx > pMesh->m_mBoneNum || indx < 0) indx = 0;
			mat = m_Bones[pMesh->m_pBoneTbl[indx]].m_mWorld;
			p1.x = pV1->p.x; p1.y = pV1->p.y; p1.z = pV1->p.z; p1.w = pV1->b1;
			D3DXVec4Transform(&p1, &p1, &mat);
			n1.x = pV1->n.x; n1.y = pV1->n.y; n1.z = pV1->n.z;
			// 法線は方向ベクトルなので並進成分を含めず回転のみ適用し、ボーン重みを乗じる
			D3DXVec3TransformNormal(&n1, &n1, &mat);
			n1 *= pV1->b1;
			indx = pV2->indx; if (indx > pMesh->m_mBoneNum || indx < 0) indx = 0;
			mat = m_Bones[pMesh->m_pBoneTbl[indx]].m_mWorld;
			p2.x = pV2->p.x; p2.y = pV2->p.y; p2.z = pV2->p.z; p2.w = pV2->b1;
			D3DXVec4Transform(&p2, &p2, &mat);
			n2.x = pV2->n.x; n2.y = pV2->n.y; n2.z = pV2->n.z;
			D3DXVec3TransformNormal(&n2, &n2, &mat);
			n2 *= pV2->b1;
			pos = (p1 + p2); norm = n1 + n2;
			if ( D3DXVec3LengthSq(&norm) > 1e-8f ) {
				D3DXVec3Normalize(&norm, &norm);
			} else {
				norm = D3DXVECTOR3(0.0f, 1.0f, 0.0f);	// 法線なし（クロス等）のフォールバック
			}
			pV1->p.x = pV2->p.x = pos.x;
			pV1->p.y = pV2->p.y = pos.y;
			pV1->p.z = pV2->p.z = pos.z;
			pV1->n.x = pV2->n.x = norm.x;
			pV1->n.y = pV2->n.y = norm.y;
			pV1->n.z = pV2->n.z = norm.z;
			pV2->u = pV1->u; pV2->v = pV1->v;
		}
		// 法線スムージング（同一位置の重複頂点をクリース角内で平均化）
		pMesh->SmoothNormals();
		// 変換結果を VB1 / VB2 にアップロード
		{
			D3D11_MAPPED_SUBRESOURCE msr = {};
			if ( SUCCEEDED( GetContext()->Map( pMesh->m_lpVB1, 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
				memcpy( msr.pData, pMesh->m_pCPUVertices, pMesh->m_VBSize );
				GetContext()->Unmap( pMesh->m_lpVB1, 0 );
			}
			if ( SUCCEEDED( GetContext()->Map( pMesh->m_lpVB2, 0, D3D11_MAP_WRITE_DISCARD, 0, &msr ) ) ) {
				memcpy( msr.pData, pMesh->m_pCPUVertices2, pMesh->m_VBSize );
				GetContext()->Unmap( pMesh->m_lpVB2, 0 );
			}
		}
		pMesh = (CMesh*)pMesh->Next;
	}
	return true;
}
//------------------------------------------------------------------------------------------//
//																							//
//																							//
//									CPC													//
//																							//
//																							//
//------------------------------------------------------------------------------------------//

//======================================================================
//
//		コンストラクタ
//
//======================================================================
CPC::CPC()
{
	m_mType				= 0;
	m_mRace				= 0;
	m_mFace				= 0;
	m_mHead				= 0;
	m_mBody				= 0;
	m_mHand				= 0;
	m_mLegs				= 0;
	m_mFoot				= 0;
	m_mInfoBody			= 0;
	m_mRightWeapon		= 0;
	m_mLeftWeapon		= 0;
	m_mRemoteWeapon		= 0;
	m_MotionLevel		= 0;
	m_MotionOffset		= 0;
	m_mInfoRWeapon		= 0;
	m_mInfoRWeapon2		= 0;
	m_mInfoLWeapon		= 0;
	m_mInfoLWeapon2		= 0;
	m_isPC				= true;
}

//======================================================================
//
//		デストラクタ
//
//======================================================================
CPC::~CPC()
{
}
//======================================================================
//
//		ボーンのカウント(ファイルが有効化の判定）
//
//======================================================================
int CPC::CountBoneFromFile( char *FileName )
{
	//====================================================
	// ファイルをメモリに取り込む
	//====================================================
	char *pdat=NULL;
	int dwSize;
	unsigned long	cnt;
	HANDLE hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
	} else {
		return 0;
	}
	//====================================================
	// ボーンのカウント
	//====================================================
	int		type,pos=0,next,count=0;
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break; 
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
		case 0x29 :
			count++;
			break;
		}
		pos+=next;
	}
	delete[] pdat;
	return count;
}

//======================================================================
//
//		テクスチャのカウント(ファイルが有効化の判定）
//
//======================================================================
int CPC::CountTextureFromFile( char *FileName )
{
	//====================================================
	// ファイルをメモリに取り込む
	//====================================================
	char *pdat=NULL;
	int dwSize;
	unsigned long	cnt;
	HANDLE hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
	} else {
		return 0;
	}
	//====================================================
	// テクスチャのカウント
	//====================================================
	int		type,pos=0,next,count=0;
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break; 
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
		case 0x20 :
			count++;
			break;
		}
		pos+=next;
	}
	delete[] pdat;
	return count;
}

bool CPC::SetInventory( int Tag, int Data ) 
{
	switch( Tag ) {
		case 0x10:
			SetType( Data );		// タイプ
			break;
		case 0x20:
			SetRace( Data );		// ボーン
			break;
		case 0x30:
			SetFace( Data );		// 顔
			break;
		case 0x40:
			SetHead( Data );		// 頭
			break;
		case 0x50:
			SetBody( Data );		// 胴
			break;
		case 0x60:
			SetHand( Data );		// 手
			break;
		case 0x70:
			SetLegs( Data );		// 脚
			break;
		case 0x80:
			SetFoot( Data );		// 足
			break;
		case 0x90:
			SetRightWeapon( Data );		// 右手武器
			break;
		case 0xa0:
			SetLeftWeapon( Data );		// 左手武器
			break;
		case 0xb0:
			SetRemoteWeapon( Data );		// 遠隔武器
			break;
		default:
			return false;
	}
	return true;
}

void CPC::SetInventoryInit( void )
{
	SetType( 0 );
	SetRace( 0 );
	SetFace( 0 );
	SetHead( 0 );
	SetBody( 0 );
	SetHand( 0 );
	SetLegs( 0 );
	SetFoot( 0 );
	SetRightWeapon( 0 );
	SetLeftWeapon( 0 );
	SetRemoteWeapon( 0 );
}

//======================================================================
//
//		モデル属性読み込み
//
//======================================================================
bool CPC::LoadInventory( char *FileName )
{
	DWORD	ver,dmy,dwSize;
	char	*pFile;

	HANDLE hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile == INVALID_HANDLE_VALUE ) return false;
	dwSize = GetFileSize(hFile,NULL);
	if( (pFile = new char[dwSize]()) == NULL ) return false;
	ReadFile(hFile,pFile,dwSize,&dmy,NULL);
	CloseHandle(hFile);
	int *ptr = (int*)pFile;
	ver =*ptr;
	if( (ver&0xff000000) != 0xfe000000 ) return false;
	SetInventoryInit();
	int ItemNum = *(ptr+2); ptr += 3;
	for( int i=0 ; i<ItemNum ; i++ ) {
		int Tag			=	*ptr++;
		int Offset		=	*ptr++;
		int DataNum		=	*ptr++;
		int ItemData	=	*((int*)(pFile+Offset));
		if( (ver&0x00ffffff) == 0x002000 && Tag!=0x10 ) 
			ItemData = _GetFileNameFromIDsub(1,ItemData);
		SetInventory( Tag, ItemData );
	}
	SAFE_DELETES( pFile );
	return true;
}

typedef struct {
	int	Tag,Offset,DataNum;
} FILEITEM ;

typedef struct {
	int	FileID,FileSize,ItemNum;
	FILEITEM	FileItem[8];
	int	ItemData[8];
} FILEDATA ;


bool CPC::LoadDefaultMotion( void )
{
	return LoadDefaultMotionTo( m_motions );
}

bool CPC::LoadDefaultMotionTo( CList& dest )
{
	char	FileName[128];

	ResolveDno( FileName, (DWORD)(0x10000+g_mBaseMotionFileNo[GetType()]) );
	LoadMotionFromFileTo( FileName, dest );
	// Body 1
	if( GetInfoLWeapon()==1 )
		ResolveDno( FileName, (DWORD)(0x10000+g_mBaseMotionFileNo[GetType()]+2) );
	else
		ResolveDno( FileName, (DWORD)(0x10000+g_mBaseMotionFileNo[GetType()]+1) );
	LoadMotionFromFileTo( FileName, dest );
	// Legs 2
	if( GetInfoBody()==2 )
		ResolveDno( FileName, (DWORD)(0x10000+g_mBaseMotionFileNo[GetType()]+4) );
	else
		ResolveDno( FileName, (DWORD)(0x10000+g_mBaseMotionFileNo[GetType()]+3) );
	LoadMotionFromFileTo( FileName, dest );
	return true;
}

//======================================================================
//
//		モデル読み込み
//
//======================================================================
bool CPC::LoadPCParts()
{
	unsigned long FVF = 0; // DX11: FVF 未使用
	HRESULT hr;
	char FileName[512];

	//==============================================================
	// データ初期化
	//==============================================================
	SetTime( 0.f );
	InitPartsData();
	InitMotionData();
	SetInfoLWeapon(-1);
	SetInfoLWeapon2(-1);
	SetInfoRWeapon(-1);
	SetInfoRWeapon2(-1);
	SetInfoBody(-1);
	if( (GetRace()&0xffff) == 0 ) return false;
	//==============================================================
	//  ファイルのロード
	//==============================================================
	// ボーンのロード
	ResolveDno(FileName,GetRace());
	if( CountBoneFromFile( FileName ) <=0 ) return false;
	hr = LoadBoneFromFile( FileName );


	// 顔　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetFace());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 1 );
	}
	// 防具　頭　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetHead());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 2 );
	}
	// 防具　胴　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetBody());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 3 );
		SetInfoBody( LoadInfoFromFile( FileName, 0x19) );
	}
	// 防具　手　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetHand());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 4 );
	}
	// 防具　脚　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetLegs());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 5 );
	}
	// 防具　足　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetFoot());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 6 );
	}
	//武器　右手　　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetRightWeapon());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 7 );
	}
	SetInfoRWeapon( LoadInfoFromFile( FileName , 0x13 ) );
	SetInfoRWeapon2( LoadInfoFromFile( FileName , 0x16 ) );
	//武器　左手　　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetLeftWeapon());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 8 );
	}
	SetInfoLWeapon( LoadInfoFromFile( FileName , 0x15 ) );
	SetInfoLWeapon2( LoadInfoFromFile( FileName , 0x13 ) );
	//遠隔　　　テクスチャ、メッシュのロード
	ResolveDno(FileName,GetRemoteWeapon());
	if( CountTextureFromFile( FileName ) > 0 ) {
		hr = LoadTextureFromFile( FileName );
		hr = LoadMeshFromFile( FileName, FVF, 9 );
	}
	CMesh *pMesh1;
	CMesh *pMesh2;
	pMesh1 = (CMesh*)m_Meshs.Top();
	while ( pMesh1 != NULL ){
		if( pMesh1->GetPartsNo() == 2 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
				if( pMesh2->GetPartsNo()==1 ) {
					if( pMesh2->GetDispCheck()<pMesh1->GetDispLevel()) 
						pMesh2->SetDispCheck( (short)pMesh1->GetDispLevel() );
				}
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		if( pMesh1->GetPartsNo() == 3 && pMesh1->GetDispLevel() == 0x12 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
				if( pMesh2->GetPartsNo()==4 )
					pMesh2->SetDispCheck( 6 );
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		if( pMesh1->GetPartsNo() == 5 && pMesh1->GetDispLevel() == 0x22 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
				if( pMesh2->GetPartsNo()==6 )
					pMesh2->SetDispCheck( 8 );
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		if( pMesh1->GetPartsNo() == 6 && pMesh1->GetDispLevel() == 0x32 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
				if( pMesh2->GetPartsNo()==5 && pMesh2->GetDispLevel() == 0x21 )
					pMesh2->SetDispCheck( 7 );
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		pMesh1 = (CMesh*)pMesh1->Next;
	}
	return true;
}

//======================================================================
//
//		モデル読み込み
//
//======================================================================
bool CPC::LoadPCMotion( int motionType )
{
	InitMotionData();
	LoadPCMotionTo( motionType, m_motions );
	SetMotion3FromList( 0, GetMotionName() );
	return true;
}

bool CPC::EnsureMotionSetLoaded( ewhm::MotionSet set )
{
	int idx = (int)set;
	if ( idx < 0 || idx >= 4 ) return false;
	if ( m_motionSetLoaded[idx] ) return true;
	if ( !LoadPCMotionTo( idx, m_motionSets[idx] ) ) return false;
	m_motionSetLoaded[idx] = true;
	return true;
}

bool CPC::LoadPCMotionTo( int motionType, CList& dest )
{
	//unsigned long FVF = (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
	//unsigned long FVF1 = (D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_DIFFUSE|D3DFVF_TEX1);
	char	FileName[128];
	BYTE	idx;
	LoadDefaultMotionTo( dest );
	switch (motionType) {
		case 1:
			idx = GetInfoRWeapon() & 0x0f;
			if (idx == g_mkatanaINFO[GetType()]) {
				ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionB2FileNo[GetType()] + 1));
				LoadMotionFromFileTo(FileName, dest);
				if (GetInfoBody() == 2)
					ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionB2FileNo[GetType()] + g_mmotionB2num[GetType()] * 2 + 1));
				else
					ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionB2FileNo[GetType()] + g_mmotionB2num[GetType()] + 1));
				LoadMotionFromFileTo(FileName, dest);
			}
			else if (idx == g_msinobiINFO[GetType()]) {
				ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionB2FileNo[GetType()]));
				LoadMotionFromFileTo(FileName, dest);
				if (GetInfoBody() == 2)
					ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionB2FileNo[GetType()] + g_mmotionB2num[GetType()] * 2));
				else
					ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionB2FileNo[GetType()] + g_mmotionB2num[GetType()]));
				LoadMotionFromFileTo(FileName, dest);
			}
			else {
				if (idx == 0xa) {
					idx = g_mmotionBnum[GetType()] - 1;
				}
				else if (idx>g_msinobiINFO[GetType()]) {
					idx--;
					if (GetType() == 3) idx--;
				}
				ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionBFileNo[GetType()] + idx));
				LoadMotionFromFileTo(FileName, dest);
				if (GetInfoBody() == 2)
					ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionBFileNo[GetType()] + g_mmotionBnum[GetType()] * 2 + idx));
				else
					ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionBFileNo[GetType()] + g_mmotionBnum[GetType()] + idx));
				LoadMotionFromFileTo(FileName, dest);
			}
			//			if( GetInfoLWeapon()==0 && (BYTE)GetInfoLWeapon2()<g_mmotionBLnum[GetType()] ) {
			if (GetInfoLWeapon() == 0 && GetInfoLWeapon2() >= 0 && GetInfoRWeapon() >= 0) {
				ResolveDno(FileName, (DWORD)(0x10000 +
					g_mMotionBLFileNo[GetType()] + g_mBLCnvTbl[GetType()][GetInfoLWeapon2()]));
				LoadMotionFromFileTo(FileName, dest);
				ResolveDno(FileName, (DWORD)(0x10000 + g_mMotionBLFileNo[GetType()] +
					g_mmotionBLnum[GetType()] * 3 + g_mBLCnvTbl[GetType()][GetInfoRWeapon()]));
				LoadMotionFromFileTo(FileName, dest);
				if (GetInfoBody() == 2) {
					ResolveDno(FileName, (DWORD)(0x10000 + g_mMotionBLFileNo[GetType()] +
						g_mmotionBLnum[GetType()] * 2 + g_mBLCnvTbl[GetType()][GetInfoLWeapon2()]));
					LoadMotionFromFileTo(FileName, dest);
					ResolveDno(FileName, (DWORD)(0x10000 + g_mMotionBLFileNo[GetType()] +
						g_mmotionBLnum[GetType()] * 5 + g_mBLCnvTbl[GetType()][GetInfoLWeapon2()]));
					LoadMotionFromFileTo(FileName, dest);
				}
				else {
					ResolveDno(FileName, (DWORD)(0x10000 + g_mMotionBLFileNo[GetType()] +
						g_mmotionBLnum[GetType()] * 1 + g_mBLCnvTbl[GetType()][GetInfoRWeapon()]));
					LoadMotionFromFileTo(FileName, dest);
					ResolveDno(FileName, (DWORD)(0x10000 + g_mMotionBLFileNo[GetType()] +
						g_mmotionBLnum[GetType()] * 4 + g_mBLCnvTbl[GetType()][GetInfoRWeapon()]));
					LoadMotionFromFileTo(FileName, dest);
				}
			}
			break;
		case 2:
			ResolveDno(FileName, (DWORD)(0x10000 + g_mMotionEFileNo[GetType()] ));
			LoadMotionFromFileTo(FileName, dest);
			if (GetInfoBody() == 2)
				ResolveDno(FileName, (DWORD)(0x10000 +
				g_mMotionEFileNo[GetType()] + g_mmotionEnum * 2));
			else
				ResolveDno(FileName, (DWORD)(0x10000 +
				g_mMotionAFileNo[GetType()] + g_mmotionEnum ));
			LoadMotionFromFileTo(FileName, dest);
			break;
		default:
			break;
	}
	return true;
}

bool	CPC::Get8010Flag( void )
{
	int		Level;
	CMesh	*pMesh;

	pMesh = (CMesh*)m_Meshs.Top();
	while ( pMesh != NULL ){
		if( pMesh->GetPartsNo() == 3  ) {
			if( (Level = pMesh->GetDispLevel()) == 0x12 ) 
				return true;
		}
		pMesh = (CMesh*)pMesh->Next;
	}
	return false;
}

//------------------------------------------------------------------------------------------//
//																							//
//																							//
//									CNPC													//
//																							//
//																							//
//------------------------------------------------------------------------------------------//

//======================================================================
//
//		コンストラクタ
//
//======================================================================
CNPC::CNPC()
{
	m_mBody				= 0;
}

//======================================================================
//
//		デストラクタ
//
//======================================================================
CNPC::~CNPC()
{
}

//======================================================================
//
//		ボーンのカウント(ファイルが有効化の判定）
//
//======================================================================
int CNPC::CountBoneFromFile( char *FileName )
{
	//====================================================
	// ファイルをメモリに取り込む
	//====================================================
	char *pdat=NULL;
	int dwSize;
	unsigned long	cnt;
	HANDLE hFile = CreateFile(FileName,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_ARCHIVE,NULL);
	if( hFile!=INVALID_HANDLE_VALUE ){
		dwSize = GetFileSize(hFile,NULL);
	    pdat = new char[dwSize]();
	    ReadFile(hFile,pdat,dwSize,&cnt,NULL);
	    CloseHandle(hFile);
	} else {
		return 0;
	}
	//====================================================
	// ボーンのカウント
	//====================================================
	int		type,pos=0,next,count=0;
	while( pos<dwSize ) {
		next = *((int*)(pdat+pos+4));next>>=3;next&=0x7ffff0;
		if( next<16 ) break; 
		if( next+pos>dwSize ) break;
		type = *((int*)(pdat+pos+4));type &=0x7f;
		switch( type ) {
		case 0x29 :
			count++;
			break;
		}
		pos+=next;
	}
	delete[] pdat;
	return count;
}

//======================================================================
//
//		モーション読み込み
//
//======================================================================
bool CNPC::LoadNPCMotion()
{
	char FileName[512];
	InitMotionData();
	if( (GetBody()&0xffff) == 0 ) return false;
	ResolveDno(FileName,GetBody());
	LoadMotionFromFile( FileName);
	SetMotion3FromList( 0, GetMotionName() );
	return true;
}

bool CNPC::LoadNPCMotionTo( CList& dest )
{
	char FileName[512];
	if( (GetBody()&0xffff) == 0 ) return false;
	ResolveDno(FileName,GetBody());
	return SUCCEEDED( LoadMotionFromFileTo( FileName, dest ) );
}

bool CNPC::EnsureMotionSetLoaded( ewhm::MotionSet set )
{
	if ( set != ewhm::MotionSet::Default ) return false;
	if ( m_motionSetLoaded[0] ) return true;
	if ( !LoadNPCMotionTo( m_motionSets[0] ) ) return false;
	m_motionSetLoaded[0] = true;
	return true;
}
//======================================================================
//
//		NPCデータ読み込み
//
//======================================================================
bool CNPC::LoadNPC()
{
	unsigned long FVF = 0, FVF1 = 0, FVF2 = 0; // DX11: FVF 未使用
	char FileName[512];

	//==============================================================
	// データ初期化
	//==============================================================
	SetTime( 0.f );
	InitPartsData();
	InitMotionData();
	if( (GetBody()&0xffff) == 0 ) return false;

	//==============================================================
	//  ファイルのロード
	//==============================================================
	ResolveDno(FileName,GetBody());
	if( CountBoneFromFile( FileName ) <= 0 ) return false;
	//==============================================================
	//  ファイルのロード
	//==============================================================
	HRESULT hr;
	// ボーンのロード
	hr = LoadBoneFromFile( FileName );
	if( hr ) return false;
	//　テクスチャ、メッシュのロード
	hr = LoadTextureFromFile( FileName );
	if( hr ) return false;
	hr = LoadMeshFromFile( FileName , FVF, 0 );
	if( hr ) return false;
	CMesh *pMesh1;
	CMesh *pMesh2;
	pMesh1 = (CMesh*)m_Meshs.Top();
	while ( pMesh1 != NULL ){
		if( pMesh1->GetPartsNo() == 2 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
				if( pMesh2->GetPartsNo()==1 ) {
					if( pMesh2->GetDispCheck()<pMesh1->GetDispLevel()) 
						pMesh2->SetDispCheck( (short)pMesh1->GetDispLevel() );
				}
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		if( pMesh1->GetPartsNo() == 3 && pMesh1->GetDispLevel() == 0x12 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
				if( pMesh2->GetPartsNo()==4 )
					pMesh2->SetDispCheck( 6 );
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		if( pMesh1->GetPartsNo() == 5 && pMesh1->GetDispLevel() == 0x22 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
//				if( pMesh2->GetPartsNo()==6 && pMesh2->GetDispLevel() == 0x31 )
				if( pMesh2->GetPartsNo()==6 )
					pMesh2->SetDispCheck( 8 );
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		if( pMesh1->GetPartsNo() == 6 && pMesh1->GetDispLevel() == 0x32 ) {
			pMesh2 = (CMesh*)m_Meshs.Top();
			while ( pMesh2 != NULL ) {
				if( pMesh2->GetPartsNo()==5 && pMesh2->GetDispLevel() == 0x21 )
					pMesh2->SetDispCheck( 7 );
				pMesh2 = (CMesh*)pMesh2->Next;
			}
		}
		pMesh1 = (CMesh*)pMesh1->Next;
	}
	LoadMotionFromFile( FileName);
	SetMotion3FromList( 0, GetMotionName() );

	return true;
}
