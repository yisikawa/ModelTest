#define _CRT_SECURE_NO_WARNINGS
#include "ExportInternal.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>

using namespace std;

static const float PAI = (3.1415926535897932384626433832795f);

ModelExportContext::ModelExportContext(CModel& model) : m_model(model) {}

static bool SetError(std::string* error, const std::string& msg)
{
	if (error) *error = msg;
	return false;
}

//======================================================================
//		Xファイル出力のタブ管理
//======================================================================
static void PrintTab(FILE* fd, int indentLevel) {
	for (int i = 0; i < indentLevel; ++i) {
		fprintf(fd, "\t");
	}
}

static int XTab = 0;

 //======================================================================
//		FBXファイルセーブ（共通の頂点結合）
//		データをFBXフォーマットで出力するための前処理を行います
//======================================================================
void ModelExportContext::OptimizeVertices(bool enable) {
	int numVer = totalVertex();
	if (m_model.m_vertexRemap.size() == (size_t)numVer && m_model.m_weldedVertices.size() > 0) {
		return;
	}
	m_model.m_vertexRemap.assign(numVer, -1);
	m_model.m_weldedVertices.clear();

	std::unordered_map<long long, std::vector<int>> spatialHash;
	const float GRID_SIZE = 0.01f;
	const float THRESHOLD_SQ = 0.0001f * 0.0001f;

	// === Phase 1: 頂点の結合（法線はゼロで初期化） ===
	unsigned int originalNo = 0;
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL) {
		CUSTOMVERTEX* pV1, * pV2;
		pV1 = pMesh->m_pCPUVertices;
		pV2 = pMesh->m_pCPUVertices2;
		for (unsigned int i = 0; i < pMesh->m_NumVertices; i++, pV1++, pV2++, originalNo++) {
			D3DXVECTOR3 vert(pV1->p.x, pV1->p.y, pV1->p.z);

			if (fabs(vert.x) > 10000.0 || fabs(vert.y) > 10000.0 || fabs(vert.z) > 10000.0) {
				vert.x = 0; vert.y = 0; vert.z = 0;
				pV1->u = 0; pV1->v = 0;
			}

			float u = (pV1->u < 0.0f) ? 0.0f : (pV1->u > 1.0f ? 1.0f : pV1->u);
			float v = (pV1->v < 0.0f) ? 0.0f : (pV1->v > 1.0f ? 1.0f : pV1->v);

			float b1_1 = pV1->b1;
			int global_bone_1 = (b1_1 > 0.0f) ? pMesh->m_pBoneTbl[pV1->indx] : -1;
			float b1_2 = pV2->b1;
			int global_bone_2 = (b1_2 > 0.0f) ? pMesh->m_pBoneTbl[pV2->indx] : -1;

			long long hx = (long long)std::floor(vert.x / GRID_SIZE);
			long long hy = (long long)std::floor(vert.y / GRID_SIZE);
			long long hz = (long long)std::floor(vert.z / GRID_SIZE);

			int foundIndex = -1;
			// 頂点統合を無効化するため、引数にフラグ設定
			if (enable) {
				// 隣接セルも検索して境界付近の頂点の結合漏れを防止
				for (long long dx = -1; dx <= 1 && foundIndex == -1; dx++) {
					for (long long dy = -1; dy <= 1 && foundIndex == -1; dy++) {
						for (long long dz = -1; dz <= 1 && foundIndex == -1; dz++) {
							long long hashKey = ((hx + dx) * 73856093LL) ^ ((hy + dy) * 19349663LL) ^ ((hz + dz) * 83492791LL);
							if (spatialHash.count(hashKey)) {
								for (int idx : spatialHash[hashKey]) {
									const WELDED_VERTEX& uvtx = m_model.m_weldedVertices[idx];
									// 位置・UV・ウェイトのみで判定（法線判定なし）
									if (D3DXVec3LengthSq(&(vert - uvtx.p)) <= THRESHOLD_SQ) {
										if (fabs(u - uvtx.u) <= 0.0001f && fabs(v - uvtx.v) <= 0.0001f) {
											if (fabs(b1_1 - uvtx.weights[0]) <= 0.0001f && fabs(b1_2 - uvtx.weights[1]) <= 0.0001f &&
												global_bone_1 == uvtx.globalBones[0] && global_bone_2 == uvtx.globalBones[1]) {
												foundIndex = idx;
												break;
											}
										}
									}
								}
							}
						}
					}
				}

			}
			if (foundIndex == -1) {
				foundIndex = (int)m_model.m_weldedVertices.size();
				WELDED_VERTEX newVtx;
				newVtx.p = vert;
				newVtx.n = D3DXVECTOR3(0, 0, 0); // 法線はゼロで初期化（Phase 2で計算）
				newVtx.u = u;
				newVtx.v = v;
				newVtx.weights[0] = b1_1;
				newVtx.weights[1] = b1_2;
				newVtx.globalBones[0] = global_bone_1;
				newVtx.globalBones[1] = global_bone_2;
				newVtx.originalIndex = originalNo;
				m_model.m_weldedVertices.push_back(newVtx);

				long long hashKey = (hx * 73856093LL) ^ (hy * 19349663LL) ^ (hz * 83492791LL);
				spatialHash[hashKey].push_back(foundIndex);
			}
			m_model.m_vertexRemap[originalNo] = foundIndex;
		}
		pMesh = (CMesh*)pMesh->Next;
	}

	// === Phase 2: 面のジオメトリから法線を計算して各頂点に加算 ===
	// Blenderの「面から法線を計算」と同等の処理
	int vCnt = 0;
	pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL) {
		WORD* pI, * pIndex;
		int i1, i2, i3, t1, t2, t3;
		int dispCheck = pMesh->GetDispCheck();
		pIndex = pMesh->m_pCPUIndices;
		CStream* pStream = (CStream*)pMesh->m_Streams.Top();
		while (pStream != NULL) {
			int dispLevel = pStream->GetDispLevel();
			if (m_model.IsPC() && dispLevel != 0 && dispLevel < dispCheck) {
				pStream = (CStream*)pStream->Next;
				continue;
			}
			pI = pIndex + pStream->GetIndexStart();
			if (pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip) {
				i1 = *pI++; i2 = *pI++;
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i3 = *pI++;
					if (i % 2) {
						if (pMesh->m_FlipFlag) { t1 = i3; t2 = i2; t3 = i1; }
						else { t1 = i1; t2 = i2; t3 = i3; }
					} else {
						if (pMesh->m_FlipFlag) { t1 = i1; t2 = i2; t3 = i3; }
						else { t1 = i3; t2 = i2; t3 = i1; }
					}
					int w1 = m_model.m_vertexRemap[t1 + vCnt];
					int w2 = m_model.m_vertexRemap[t2 + vCnt];
					int w3 = m_model.m_vertexRemap[t3 + vCnt];
					// 退化三角形をスキップ
					if (w1 != w2 && w2 != w3 && w1 != w3) {
						D3DXVECTOR3 edge1 = m_model.m_weldedVertices[w2].p - m_model.m_weldedVertices[w1].p;
						D3DXVECTOR3 edge2 = m_model.m_weldedVertices[w3].p - m_model.m_weldedVertices[w1].p;
						D3DXVECTOR3 faceNormal;
						D3DXVec3Cross(&faceNormal, &edge1, &edge2);
						// 面法線を各頂点に加算
						m_model.m_weldedVertices[w1].n += faceNormal;
						m_model.m_weldedVertices[w2].n += faceNormal;
						m_model.m_weldedVertices[w3].n += faceNormal;
					}
					i1 = i2; i2 = i3;
				}
			} else if (pStream->m_PrimitiveType == ewhm::Topology::TriangleList) {
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i1 = *pI++; i2 = *pI++; i3 = *pI++;
					if (pMesh->m_FlipFlag) { t1 = i1; t2 = i2; t3 = i3; }
					else { t1 = i3; t2 = i2; t3 = i1; }
					int w1 = m_model.m_vertexRemap[t1 + vCnt];
					int w2 = m_model.m_vertexRemap[t2 + vCnt];
					int w3 = m_model.m_vertexRemap[t3 + vCnt];
					if (w1 != w2 && w2 != w3 && w1 != w3) {
						D3DXVECTOR3 edge1 = m_model.m_weldedVertices[w2].p - m_model.m_weldedVertices[w1].p;
						D3DXVECTOR3 edge2 = m_model.m_weldedVertices[w3].p - m_model.m_weldedVertices[w1].p;
						D3DXVECTOR3 faceNormal;
						D3DXVec3Cross(&faceNormal, &edge1, &edge2);
						m_model.m_weldedVertices[w1].n += faceNormal;
						m_model.m_weldedVertices[w2].n += faceNormal;
						m_model.m_weldedVertices[w3].n += faceNormal;
					}
				}
			}
			pStream = (CStream*)pStream->Next;
		}
		vCnt += pMesh->m_NumVertices;
		pMesh = (CMesh*)pMesh->Next;
	}

	// === Phase 3: 加算された法線を正規化して平均法線を得る ===
	for (size_t i = 0; i < m_model.m_weldedVertices.size(); i++) {
		D3DXVec3Normalize(&m_model.m_weldedVertices[i].n, &m_model.m_weldedVertices[i].n);
	}
}

//======================================================================
//		Xファイルセーブ
//		データをDirectXフォーマットで出力します
//======================================================================
bool ModelExportContext::ExportX(ewhm::MotionSet set, const char* path, std::string* error)
{
	int idx = (int)set;
	if (idx < 0 || idx >= 4) return SetError(error, "Invalid motion set");
	if (!m_model.m_motionSetLoaded[idx]) return SetError(error, "Motion set is not loaded");
	if (path == NULL || *path == '\0') return SetError(error, "Invalid export path");

	const std::string outPath = ExportUtil::EnsureExtension(std::string(path), ".x");
	const std::string FPath = ExportUtil::StripExtension(outPath, ".x");
	const std::string FName = ExportUtil::FileTitle(FPath);

	D3DXMATRIX lmatrix;
	D3DXMATRIX rootMatrix, mat;

	D3DXMatrixRotationY(&mat, (float)(PAI / 2.));
	D3DXMatrixRotationZ(&rootMatrix, (float)PAI);
	rootMatrix *= mat;
	D3DXMatrixIdentity(&lmatrix);
	XTab = 0; // タブ変数の初期化

	FILE* fd = fopen(outPath.c_str(), "w");
	if (fd == NULL) return SetError(error, "Cannot open output file: " + outPath);
	fprintf(fd, "xof 0303txt 0032\n\n");
	fprintf(fd, "AnimTickPerSecond {\n\t\t3000;\n\t}\n");
	PrintTab(fd, XTab); fprintf(fd, "Frame Scene_Root {\n"); XTab++;
	outputMatrix(fd, &rootMatrix);
	PrintTab(fd, XTab); fprintf(fd, "Frame body {\n"); XTab++;
	outputMatrix(fd, &lmatrix);
#if 0
	outputMultiMeshX(FPath, FName, fd); // スキンマルチメッシュ　部品交換用
#else
	PrintTab(fd, XTab); fprintf(fd, "Mesh {\n");  XTab++;// スキンワンメッシュ用
	std::string pngErr;
	if (!outputMeshX(FPath, FName, fd, &pngErr)) {// スキンワンメッシュ用
		fclose(fd);
		return SetError(error, pngErr.empty() ? "Failed to save texture PNG" : pngErr);
	}
	outputSkinX(fd);// スキンワンメッシュ用
	--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");// スキンワンメッシュ用
#endif
	--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
	outputFrameX(fd);
	--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");

	// モーションセットからモーション名（先頭3文字、重複なし）を収集して出力する
	std::vector<std::string> names = m_model.GetMotionNamesFromSet(set);
	for (size_t i = 0; i < names.size(); i++) {
		CMotionElement motionArray[128];
		if (!m_model.ApplyMotionFromSet(set, names[i].c_str(), motionArray)) {
			fclose(fd);
			return SetError(error, "Failed to apply motion: " + names[i]);
		}
		outputAnimationSet(fd, names[i].c_str(), motionArray);
	}
	fclose(fd);
	return true;
}

bool ModelExportContext::outputConvMatrix(FILE* fd, D3DXMATRIX* iMatrix) {
	if (fd == NULL || iMatrix == NULL) return false;
	D3DXVECTOR3	vec, tvec;

	vec.x = iMatrix->_41; vec.y = iMatrix->_42; vec.z = iMatrix->_43;
	fprintf(fd, "    Translate %6.6f,%6.6f,%6.6f\n", vec.x, vec.y, vec.z);
	tvec.x = iMatrix->_11; tvec.y = iMatrix->_12; vec.z = iMatrix->_13;
	vec.x = D3DXVec3Length(&tvec);
	tvec.x = iMatrix->_21; tvec.y = iMatrix->_22; vec.z = iMatrix->_23;
	vec.y = D3DXVec3Length(&tvec);
	tvec.x = iMatrix->_31; tvec.y = iMatrix->_32; vec.z = iMatrix->_33;
	vec.z = D3DXVec3Length(&tvec);
	fprintf(fd, "    Scale %6.6f,%6.6f,%6.6f\n", vec.x, vec.y, vec.z);
	fprintf(fd, " FrameTransformMatrix {\n");
	outputMatrixSub(fd, iMatrix);
	fprintf(fd, " }\n");
	return true;
}

bool ModelExportContext::outputMatrix(FILE* fd, D3DXMATRIX* iMatrix) {

	if (fd == NULL || iMatrix == NULL) return false;
	PrintTab(fd, XTab); fprintf(fd, "FrameTransformMatrix {\n"); XTab++;
	outputMatrixSub(fd, iMatrix);
	--XTab; PrintTab(fd, XTab); fprintf(fd, " }\n");
	return true;
}

bool ModelExportContext::outputMatrixSub(FILE* fd, D3DXMATRIX* iMatrix) {

	if (fd == NULL || iMatrix == NULL) return false;
	PrintTab(fd, XTab); fprintf(fd, "%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f;;\n"
		, iMatrix->_11, iMatrix->_12, iMatrix->_13, iMatrix->_14, iMatrix->_21, iMatrix->_22, iMatrix->_23, iMatrix->_24,
		iMatrix->_31, iMatrix->_32, iMatrix->_33, iMatrix->_34, iMatrix->_41, iMatrix->_42, iMatrix->_43, iMatrix->_44);
	return true;
}


bool ModelExportContext::outputMeshX(const std::string& FPath, const std::string& FName, FILE* fd, std::string* error) {
	if (fd == NULL) return false;
	const std::string fpath = ExportUtil::DirectoryPart(FPath);
	CMaterial* pMaterial = (CMaterial*)m_model.m_Materials.Top();
	while (pMaterial != NULL)
	{
		char texName[256];
		ExportUtil::strcpynosp(texName, pMaterial->m_Name);
		ExportUtil::Trim(texName);
		const std::string texpath = fpath + texName + ".png";
		if (!SaveTextureToPNG(texpath.c_str(), pMaterial->GetTextureData())) {
			if (error) *error = "Failed to save texture PNG: " + texpath;
			return false;
		}
		pMaterial = (CMaterial*)pMaterial->Next;

	}
	OptimizeVertices(false);
	outputVertex(fd);
	outputFace(fd);
	//法線出力
	PrintTab(fd, XTab); fprintf(fd, "MeshNormals {\n"); XTab++;
	outputNormal(fd);
	outputNormalFace(fd);
	--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
	outputTexCoord(fd);
	outputVerDup(fd);
	outputMaterialList(FPath, FName, fd);
	return true;
}


bool ModelExportContext::outputMultiMeshX(const std::string& FPath, const std::string& FName, FILE* fd) {
	int partsNo = 1;
	D3DXMATRIX lmatrix;
	D3DXMatrixIdentity(&lmatrix);

	const std::string fpath = ExportUtil::DirectoryPart(FPath);
	CMaterial* pMaterial = (CMaterial*)m_model.m_Materials.Top();
	while (pMaterial != NULL)
	{
		char texName[256]; ExportUtil::strcpynosp(texName, pMaterial->m_Name); ExportUtil::Trim(texName);
		const std::string texpath = fpath + texName + ".png";
		if (!SaveTextureToPNG(texpath.c_str(), pMaterial->GetTextureData())) return false;
		pMaterial = (CMaterial*)pMaterial->Next;

	}
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL) {
		// 面数カウント
		int dispCheck = pMesh->GetDispCheck();
		int numFace = pMesh->cntNumFace();
		// フレーム出力
		fprintf(fd, " Frame Parts%03d {\n", partsNo);
		outputMatrix(fd, &lmatrix);
		// メッシュ名出力
		fprintf(fd, " Mesh Parts%03d {\n", partsNo);
		//fprintf(fd, " Mesh %s {\n", pMesh->m_Name);
		pMesh->prtVertex(fd);
		pMesh->prtFace(fd);
		//法線出力
		fprintf(fd, "MeshNormals {\n");
		// 法線頂点出力
		pMesh->prtNormal(fd);
		// 法線面数出力
		pMesh->prtFace(fd);
		fprintf(fd, "     }\n");
		// テクスチャ座標出力
		pMesh->prtTexCoord(fd);

		//　マテリアル出力
		fprintf(fd, " MeshMaterialList {\n");
		pMesh->prtMaterialList(fd);
		pMesh->prtMaterial(const_cast<char*>(FPath.c_str()), const_cast<char*>(FName.c_str()), fd);
		fprintf(fd, "}\n");
		fprintf(fd, "   XSkinMeshHeader {\n");
		fprintf(fd, "         2;\n");
		fprintf(fd, "         2;\n");
		int cntSkinWeights = 0;
		for (int i = 0; i < m_model.m_nBone; i++) {
			int	 boneCnt = pMesh->cntBone2Ver(i);
			if (boneCnt > 0) cntSkinWeights++;
		}
		fprintf(fd, "         %d;\n", cntSkinWeights);
		fprintf(fd, "  }\n");
		D3DXMATRIX iMatrix;
		D3DXMatrixIdentity(&iMatrix);
		for (int i = 0; i < m_model.m_nBone; i++) {
			int	 boneCnt = pMesh->cntBone2Ver(i);
			if (boneCnt <= 0) continue;
			fprintf(fd, " SkinWeights {\n");
			fprintf(fd, " \"Bone%03d\";\n", i);
			fprintf(fd, "   %d;\n", boneCnt);
			pMesh->prtBone2VerNo(fd, i);
			pMesh->prtBone2VerWeight(fd, i);
			iMatrix = m_model.m_Bones[i].m_mInvTrans;
			outputMatrixSub(fd, &iMatrix);
			fprintf(fd, " }\n");
		}
		fprintf(fd, "}\n"); // メッシュ終了
		fprintf(fd, "}\n"); // フレーム終了
		partsNo++;
		pMesh = (CMesh*)pMesh->Next;
	}
	return true;
}

bool ModelExportContext::outputSkinX(FILE* fd) {
	if (fd == NULL) return false;
	PrintTab(fd, XTab); fprintf(fd, "XSkinMeshHeader {\n"); XTab++;
	PrintTab(fd, XTab); fprintf(fd, "2;\n");
	PrintTab(fd, XTab); fprintf(fd, "2;\n");
	int cntSkinWeights = 0;
	for (int i = 0; i < m_model.m_nBone; i++) {
		int	 boneCnt = countBone2Ver(i);
		if (boneCnt > 0) cntSkinWeights++;
	}
	PrintTab(fd, XTab); fprintf(fd, "%d;\n", cntSkinWeights);
	--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
	D3DXMATRIX iMatrix;
	D3DXMatrixIdentity(&iMatrix);
	for (int i = 0; i < m_model.m_nBone; i++) {
		int	 boneCnt = countBone2Ver(i);
		if (boneCnt <= 0) continue;
		PrintTab(fd, XTab); fprintf(fd, "SkinWeights {\n"); XTab++;
		PrintTab(fd, XTab); fprintf(fd, "\"Bone%03d\";\n", i); XTab++;
		PrintTab(fd, XTab); fprintf(fd, "%d;\n", boneCnt); XTab++;
		outputSkinWeights(fd, i);
		iMatrix = m_model.m_Bones[i].m_mInvTrans;
		outputMatrixSub(fd, &iMatrix);
		XTab -= 3; PrintTab(fd, XTab); fprintf(fd, "}\n");
	}
	return true;
}

bool ModelExportContext::outputSkinWeights(FILE* fd, int boneNo) {
	outputBone2VerNo(fd, boneNo);
	outputBone2VerWeight(fd, boneNo);
	return true;
}


bool ModelExportContext::outputFrameX(FILE* fd) {
	D3DXMATRIX iMatrix;
	int cnt = 0;
	if (fd == NULL) return false;
	PrintTab(fd, XTab); fprintf(fd, "Frame Bone000 {\n"); XTab++;
	iMatrix = m_model.m_Bones[0].m_mTransform;
	//iMatrix = m_mRootTransform;
	outputMatrix(fd, &iMatrix);
	cnt = outputFrameXsub(fd, 0);
	--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
	return true;
}

int ModelExportContext::outputFrameXsub(FILE* fd, int boneNo) {
	int noChild = 0;
	static int callCnt = 0;
	D3DXMATRIX iMatrix;
	D3DXMatrixIdentity(&iMatrix);
	for (int i = boneNo + 1; i < m_model.m_nBone; i++) {
		if (m_model.m_Bones[i].m_pParent != NULL &&
			m_model.m_Bones[i].m_mParent == boneNo) {
			//int	 boneCnt = countBone2Ver(i);
			//if (boneCnt > 0) {
			PrintTab(fd, XTab); fprintf(fd, "Frame Bone%03d {\n", i); XTab++;
			iMatrix = m_model.m_Bones[i].m_mTransform;
			outputMatrix(fd, &iMatrix);
			outputFrameXsub(fd, i);
			--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
			//}
			//else {
			//	outputFrameXsub(fd, i);
			//}
			callCnt++;
		}
		else {
			noChild++;
		}
	}
	return callCnt;
}

bool ModelExportContext::outputAnimationSet(FILE* fd, const char* nameMotion, CMotionElement* motionArray) {
	if (fd == NULL) return false;
	PrintTab(fd, XTab); fprintf(fd, "AnimationSet %s {\n", nameMotion); XTab++;
	for (int i = 0; i < m_model.m_nBone; i++) {
		outputAnimationX(fd, i, motionArray);
	}
	--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
	return true;
}

bool ModelExportContext::outputAnimationX(FILE* fd, int boneNo, CMotionElement* motionArray) {

	if (fd == NULL || motionArray == NULL) return false;
	D3DXMATRIX iMatrix;
	int tboneNo = boneNo;
	int keyNum = (int)motionArray[tboneNo].m_RotationKeyNum;
	int tkeyNum = keyNum;
	if (keyNum <= 0) {
		tboneNo = 0;
		tkeyNum = (int)motionArray[tboneNo].m_RotationKeyNum;
	}
	PrintTab(fd, XTab); fprintf(fd, "Animation {\n"); XTab++;
	PrintTab(fd, XTab); fprintf(fd, "{ Bone%03d }\n", boneNo);XTab++;
	PrintTab(fd, XTab); fprintf(fd, "AnimationKey {\n"); XTab++;
	PrintTab(fd, XTab); fprintf(fd, "4;\n");
	PrintTab(fd, XTab); fprintf(fd, "%d;\n", tkeyNum); XTab++;
	bool notfirst = false;
	for (int i = 0; i < tkeyNum; i++) {
		float fTime = (float)motionArray[tboneNo].m_pRotationKeys[i].Time;
		if (keyNum > 0) {
			D3DXMATRIX animMat;
			motionArray[tboneNo].GetAnimationMatrix(i, &m_model.m_Bones[tboneNo].m_mTransform, &animMat);
			iMatrix = m_model.m_Bones[tboneNo].m_mTransform;
			iMatrix *= animMat;
		}
		else {
			iMatrix = m_model.m_Bones[boneNo].m_mTransform;
		}
		if (notfirst)
			fprintf(fd, ",\n");
		else
			notfirst = true;
		PrintTab(fd, XTab);
		fprintf(fd, " %d;16; %6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f,%6.6f;;",
			(int)(fTime * 0.01), iMatrix._11, iMatrix._12, iMatrix._13, iMatrix._14, iMatrix._21, iMatrix._22, iMatrix._23, iMatrix._24,
			iMatrix._31, iMatrix._32, iMatrix._33, iMatrix._34, iMatrix._41, iMatrix._42, iMatrix._43, iMatrix._44);
	}
	fprintf(fd, ";\n");
	XTab -= 2; PrintTab(fd, XTab); fprintf(fd, "}\n");
	XTab -= 2; PrintTab(fd, XTab); fprintf(fd, "}\n");
	return true;
}

int ModelExportContext::totalVertex(void) {
	int numVer = 0;

	// 頂点数カウント
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL)
	{
		numVer += pMesh->m_NumVertices;
		pMesh = (CMesh*)pMesh->Next;
	}
	return numVer;
}

int ModelExportContext::totalFace(void) {
	int numFace = 0;

	// 面数カウント
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL)
	{
		int dispCheck = pMesh->GetDispCheck();
		int fCnt = 0;
		CStream* pStream = (CStream*)pMesh->m_Streams.Top();
		while (pStream != NULL) {
			fCnt += pStream->GetFaceCount();
			int	dispLevel = pStream->GetDispLevel();
			if (m_model.IsPC() == false || dispLevel == 0 || dispLevel >= dispCheck) {
				numFace += pStream->GetFaceCount();
			}
			pStream = (CStream*)pStream->Next;
		}
		if (pMesh->m_NumFaces != (unsigned long)fCnt) {
			pMesh->m_NumFaces = fCnt;
		}
		pMesh = (CMesh*)pMesh->Next;
	}
	return numFace;
}

bool ModelExportContext::outputVertex(FILE* fd) {
	int numVer = (int)m_model.m_weldedVertices.size();
	//頂点数出力
	PrintTab(fd, XTab); fprintf(fd, "%d;\n", numVer); XTab++;
	// 頂点座標出力
	bool notfirst = false;
	for (size_t i = 0; i < m_model.m_weldedVertices.size(); i++) {
		if (notfirst)
			fprintf(fd, ",\n");
		else
			notfirst = true;
		PrintTab(fd, XTab); fprintf(fd, "%6.6f;%6.6f;%6.6f;", m_model.m_weldedVertices[i].p.x, m_model.m_weldedVertices[i].p.y, m_model.m_weldedVertices[i].p.z);
	}
	fprintf(fd, ";\n");--XTab;
	return true;
}


bool ModelExportContext::outputFace(FILE* fd) {
	int numVer = totalVertex();
	int numFace = totalFace();
	// 面数出力
	PrintTab(fd, XTab); fprintf(fd, "%d;\n", numFace); XTab++;
	// パッチ出力
	int vCnt = 0, fCnt = 0;
	bool notfirst = false;
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL) {
		WORD* pI, * pIndex;
		int				i1, i2, i3, t1, t2, t3;
		CUSTOMVERTEX* pV;
		int dispCheck = pMesh->GetDispCheck();
		pIndex = pMesh->m_pCPUIndices;
		pV = pMesh->m_pCPUVertices;
		CStream* pStream = (CStream*)pMesh->m_Streams.Top();
		while (pStream != NULL) {
			int	dispLevel = pStream->GetDispLevel();
			if (m_model.IsPC() && dispLevel != 0 && dispLevel < dispCheck) {
				pStream = (CStream*)pStream->Next;
				continue;
			}
			pI = pIndex + pStream->GetIndexStart();
			if (pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip) {
				i1 = *pI++; i2 = *pI++;
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i3 = *pI++;
					if (i % 2) {
						if (pMesh->m_FlipFlag) {
							t1 = i3; t2 = i2; t3 = i1;
						}
						else {
							t1 = i1; t2 = i2; t3 = i3;
						}
					}
					else {
						if (pMesh->m_FlipFlag) {
							t1 = i1; t2 = i2; t3 = i3;
						}
						else {
							t1 = i3; t2 = i2; t3 = i1;
						}
					}
					if (notfirst)
						fprintf(fd, ",\n");
					else
						notfirst = true;
					// 旧実装は TriangleStrip のみ生インデックスを出力していたが、
					// TriangleList / outputNormalFace と同様に頂点リマップを適用する（意図的な修正）。
					PrintTab(fd, XTab); fprintf(fd, "3;%d,%d,%d;", m_model.m_vertexRemap[t1 + vCnt], m_model.m_vertexRemap[t2 + vCnt], m_model.m_vertexRemap[t3 + vCnt]);
					i1 = i2; i2 = i3;
				}
			}
			else if (pStream->m_PrimitiveType == ewhm::Topology::TriangleList) {
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i1 = *pI++; i2 = *pI++; i3 = *pI++;
					if (pMesh->m_FlipFlag) {
						t1 = i1; t2 = i2; t3 = i3;
					}
					else {
						t1 = i3; t2 = i2; t3 = i1;
					}
					if (notfirst)
						fprintf(fd, ",\n");
					else
						notfirst = true;
					PrintTab(fd, XTab); fprintf(fd, "3;%d,%d,%d;", m_model.m_vertexRemap[t1 + vCnt], m_model.m_vertexRemap[t2 + vCnt], m_model.m_vertexRemap[t3 + vCnt]);
				}
			}
			fCnt += pStream->GetFaceCount();
			pStream = (CStream*)pStream->Next;
		}
		//if (pMesh->Next != NULL) fprintf(fd, ",\n");
		vCnt += pMesh->m_NumVertices;
		pMesh = (CMesh*)pMesh->Next;
	}
	(void)numVer; (void)fCnt;
	fprintf(fd, ";\n"); --XTab;
	return true;
}

bool ModelExportContext::outputNormal(FILE* fd) {
	int numVer = (int)m_model.m_weldedVertices.size();
	// 法線数出力
	PrintTab(fd, XTab); fprintf(fd, "%d;\n", numVer); XTab++;
	// 法線ベクトル出力
	bool notfirst = false;
	for (size_t i = 0; i < m_model.m_weldedVertices.size(); i++) {
		if (notfirst)
			fprintf(fd, ",\n");
		else
			notfirst = true;
		PrintTab(fd, XTab); fprintf(fd, "%6.6f;%6.6f;%6.6f;", m_model.m_weldedVertices[i].n.x, m_model.m_weldedVertices[i].n.y, m_model.m_weldedVertices[i].n.z);
	}
	fprintf(fd, ";\n"); --XTab;
	return true;
}

bool ModelExportContext::outputNormalFace(FILE* fd) {
	int numFace = totalFace();
	// 面数出力
	PrintTab(fd, XTab); fprintf(fd, "%d;\n", numFace); XTab++;
	// パッチ出力
	int vCnt = 0, fCnt = 0;
	bool notfirst = false;
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL) {
		WORD* pI, * pIndex;
		int				i1, i2, i3, t1, t2, t3;
		CUSTOMVERTEX* pV;
		int dispCheck = pMesh->GetDispCheck();
		pIndex = pMesh->m_pCPUIndices;
		pV = pMesh->m_pCPUVertices;
		CStream* pStream = (CStream*)pMesh->m_Streams.Top();
		while (pStream != NULL) {
			int	dispLevel = pStream->GetDispLevel();
			if (m_model.IsPC() && dispLevel != 0 && dispLevel < dispCheck) {
				pStream = (CStream*)pStream->Next;
				continue;
			}
			pI = pIndex + pStream->GetIndexStart();
			if (pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip) {
				i1 = *pI++; i2 = *pI++;
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i3 = *pI++;
					if (i % 2) {
						if (pMesh->m_FlipFlag) { t1 = i3; t2 = i2; t3 = i1; } else { t1 = i1; t2 = i2; t3 = i3; }
					} else {
						if (pMesh->m_FlipFlag) { t1 = i1; t2 = i2; t3 = i3; } else { t1 = i3; t2 = i2; t3 = i1; }
					}
					if (notfirst) fprintf(fd, ",\n"); else notfirst = true;
					PrintTab(fd, XTab); fprintf(fd, "3;%d,%d,%d;", m_model.m_vertexRemap[t1 + vCnt], m_model.m_vertexRemap[t2 + vCnt], m_model.m_vertexRemap[t3 + vCnt]);
					i1 = i2; i2 = i3;
				}
			}
			else if (pStream->m_PrimitiveType == ewhm::Topology::TriangleList) {
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i1 = *pI++; i2 = *pI++; i3 = *pI++;
					if (pMesh->m_FlipFlag) { t1 = i1; t2 = i2; t3 = i3; } else { t1 = i3; t2 = i2; t3 = i1; }
					if (notfirst) fprintf(fd, ",\n"); else notfirst = true;
					PrintTab(fd, XTab); fprintf(fd, "3;%d,%d,%d;", m_model.m_vertexRemap[t1 + vCnt], m_model.m_vertexRemap[t2 + vCnt], m_model.m_vertexRemap[t3 + vCnt]);
				}
			}
			fCnt += pStream->GetFaceCount();
			pStream = (CStream*)pStream->Next;
		}
		vCnt += pMesh->m_NumVertices;
		pMesh = (CMesh*)pMesh->Next;
	}
	(void)fCnt;
	fprintf(fd, ";\n"); --XTab;
	return true;
}

bool ModelExportContext::outputTexCoord(FILE* fd) {
	int numVer = (int)m_model.m_weldedVertices.size();

	// テクスチャu,v出力
	PrintTab(fd, XTab); fprintf(fd, "MeshTextureCoords {\n"); XTab++;
	// uv数出力
	PrintTab(fd, XTab); fprintf(fd, "%d;\n", numVer); XTab++;
	// テクスチャU,V出力
	bool notfirst = false;
	for (size_t i = 0; i < m_model.m_weldedVertices.size(); i++) {
		if (notfirst)
			fprintf(fd, ",\n");
		else
			notfirst = true;

		float u = m_model.m_weldedVertices[i].u;
		float v = m_model.m_weldedVertices[i].v;
		if (u < 0.0f) u = 0.0f;
		if (v < 0.0f) v = 0.0f;
		if (u > 1.0f) u = 1.0f;
		if (v > 1.0f) v = 1.0f;
		PrintTab(fd, XTab); fprintf(fd, "%4.6f;%4.6f;", u, v);
	}
	fprintf(fd, ";\n");
	XTab -= 2; PrintTab(fd, XTab); fprintf(fd, "}\n");
	return true;
}

bool ModelExportContext::outputVerDup(FILE* fd) {
	int numVer = (int)m_model.m_weldedVertices.size();
	// 頂点重複リスト
	PrintTab(fd, XTab); fprintf(fd, " VertexDuplicationIndices {\n"); XTab++;
	PrintTab(fd, XTab); fprintf(fd, " %d;\n", numVer);
	PrintTab(fd, XTab); fprintf(fd, " %d;\n", numVer); XTab++;
	for (int i = 0; i < numVer; i++) {
		if (i > 0) fprintf(fd, ",\n");
		PrintTab(fd, XTab); fprintf(fd, "%d", i);
	}
	fprintf(fd, ";\n");
	XTab -= 2; PrintTab(fd, XTab); fprintf(fd, "}\n");
	return true;
}

bool ModelExportContext::outputMaterialList(const std::string& FPath, const std::string& FName, FILE* fd) {
	int numFace = totalFace();
	int vCnt = 0, fCnt = 0;
	// meshマテリアルリスト出力
	PrintTab(fd, XTab); fprintf(fd, "MeshMaterialList {\n"); XTab++;
	// マテリアル数出力
	PrintTab(fd, XTab); fprintf(fd, "%lu;\n", m_model.m_Materials.Count); XTab++;
	// 面数出力
	PrintTab(fd, XTab); fprintf(fd, " %d;\n", numFace); XTab++;
	// マテリアル番号出力
	bool notfirst = false;
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL) {
		WORD* pI, * pIndex;
		int				i1, i2, i3, t1, t2, t3;
		CUSTOMVERTEX* pV;
		int dispCheck = pMesh->GetDispCheck();
		pIndex = pMesh->m_pCPUIndices;
		pV = pMesh->m_pCPUVertices;
		CStream* pStream = (CStream*)pMesh->m_Streams.Top();
		while (pStream != NULL) {
			int	dispLevel = pStream->GetDispLevel();
			if (m_model.IsPC() && dispLevel != 0 && dispLevel < dispCheck) {
				pStream = (CStream*)pStream->Next;
				continue;
			}
			pI = pIndex + pStream->GetIndexStart();
			if (pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip) {
				i1 = *pI++; i2 = *pI++;
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i3 = *pI++;
					if (i % 2) {
						if (pMesh->m_FlipFlag) {
							t1 = i3; t2 = i2; t3 = i1;
						}
						else {
							t1 = i1; t2 = i2; t3 = i3;
						}
					}
					else {
						if (pMesh->m_FlipFlag) {
							t1 = i1; t2 = i2; t3 = i3;
						}
						else {
							t1 = i3; t2 = i2; t3 = i1;
						}
					}
					if (notfirst)
						fprintf(fd, ",\n");
					else
						notfirst = true;
					PrintTab(fd, XTab); fprintf(fd, "%d", pStream->m_texNo);
					i1 = i2; i2 = i3;
				}
			}
			else if (pStream->m_PrimitiveType == ewhm::Topology::TriangleList) {
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i1 = *pI++; i2 = *pI++; i3 = *pI++;
					if (pMesh->m_FlipFlag) {
						t1 = i1; t2 = i2; t3 = i3;
					}
					else {
						t1 = i3; t2 = i2; t3 = i1;
					}
					if (notfirst)
						fprintf(fd, ",\n");
					else
						notfirst = true;
					PrintTab(fd, XTab); fprintf(fd, "%d", pStream->m_texNo);
				}
			}
			fCnt += pStream->GetFaceCount();
			pStream = (CStream*)pStream->Next;
		}
		vCnt += pMesh->m_NumVertices;
		pMesh = (CMesh*)pMesh->Next;
	}
	(void)fCnt; (void)vCnt;
	fprintf(fd, ";\n");
	outputMaterial(FPath, FName, fd);
	XTab -= 3; PrintTab(fd, XTab); fprintf(fd, "}\n");
	return true;
}

bool ModelExportContext::outputMaterial(const std::string& FPath, const std::string& FName, FILE* fd) {
	(void)FPath; (void)FName;
	// material出力
	int count = 0;
	CMaterial* pMaterial = (CMaterial*)m_model.m_Materials.Top();
	while (pMaterial != NULL)
	{
		PrintTab(fd, XTab); fprintf(fd, "Material {\n"); XTab++;
		PrintTab(fd, XTab); fprintf(fd, "1.000;1.000;1.000;1.000;;\n");
		PrintTab(fd, XTab); fprintf(fd, "0.000;\n");
		PrintTab(fd, XTab); fprintf(fd, "1.000;1.000;1.000;;\n");
		PrintTab(fd, XTab); fprintf(fd, "0.000;0.000;0.000;;\n");
		PrintTab(fd, XTab); fprintf(fd, "TextureFilename {\n"); XTab++;
		char texName[256]; ExportUtil::strcpynosp(texName, pMaterial->m_Name); ExportUtil::Trim(texName);
		PrintTab(fd, XTab); fprintf(fd, "\"%s.png\";\n", texName);
		--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
		--XTab; PrintTab(fd, XTab); fprintf(fd, "}\n");
		pMaterial = (CMaterial*)pMaterial->Next;
		count++;
	}
	return true;
}

int ModelExportContext::countBone2Ver(int boneNo) {
	int	 boneCnt = 0;
	int numVer = (int)m_model.m_weldedVertices.size();
	for (int i = 0; i < numVer; i++) {
		const WELDED_VERTEX& vtx = m_model.m_weldedVertices[i];
		if ((vtx.weights[0] > 0.f && vtx.globalBones[0] == boneNo) ||
			(vtx.weights[1] > 0.f && vtx.globalBones[1] == boneNo)) {
			boneCnt++;
		}
	}
	return boneCnt;
}

bool ModelExportContext::outputBone2VerNo(FILE* fd, int boneNo) {
	bool notfirst = false;
	int numVer = (int)m_model.m_weldedVertices.size();
	for (int i = 0; i < numVer; i++) {
		const WELDED_VERTEX& vtx = m_model.m_weldedVertices[i];
		if (vtx.weights[0] > 0.f && vtx.globalBones[0] == boneNo) {
			if (notfirst) fprintf(fd, ",\n"); else notfirst = true;
			PrintTab(fd, XTab); fprintf(fd, "%5d", i);
		} else if (vtx.weights[1] > 0.f && vtx.globalBones[1] == boneNo) {
			if (notfirst) fprintf(fd, ",\n"); else notfirst = true;
			PrintTab(fd, XTab); fprintf(fd, "%5d", i);
		}
	}
	fprintf(fd, ";\n");
	return true;
}

bool ModelExportContext::outputBone2VerWeight(FILE* fd, int boneNo) {
	bool notfirst = false;
	int numVer = (int)m_model.m_weldedVertices.size();
	for (int i = 0; i < numVer; i++) {
		const WELDED_VERTEX& vtx = m_model.m_weldedVertices[i];
		if (vtx.weights[0] > 0.f && vtx.globalBones[0] == boneNo) {
			if (notfirst) fprintf(fd, ",\n"); else notfirst = true;
			float weight = vtx.weights[0];
			if (weight < 0.0f) weight = 0.0f;
			if (weight > 1.0f) weight = 1.0f;
			PrintTab(fd, XTab); fprintf(fd, "%1.6f", weight);
		} else if (vtx.weights[1] > 0.f && vtx.globalBones[1] == boneNo) {
			if (notfirst) fprintf(fd, ",\n"); else notfirst = true;
			float weight = vtx.weights[1];
			if (weight < 0.0f) weight = 0.0f;
			if (weight > 1.0f) weight = 1.0f;
			PrintTab(fd, XTab); fprintf(fd, "%1.6f", weight);
		}
	}
	fprintf(fd, ";\n");
	return true;
}

//======================================================================
//
//		MQOセーブ
//
//		データをMQOフォーマットで出力します
//======================================================================
bool ModelExportContext::ExportMqo(const char* path, std::string* error)
{
	if (path == NULL || *path == '\0') return SetError(error, "Invalid export path");

	const std::string outPath = ExportUtil::EnsureExtension(std::string(path), ".mqo");
	const std::string FPath = ExportUtil::StripExtension(outPath, ".mqo");
	const std::string FName = ExportUtil::FileTitle(FPath);

	FILE* fd = fopen(outPath.c_str(), "w");
	if (fd == NULL) return SetError(error, "Cannot open output file: " + outPath);
	fprintf(fd, "Metasequoia Document\nFormat Text Ver 1.0\n\nScene {\n");
	fprintf(fd, "	pos 0.0000 0.0000 5000.0000\n");
	fprintf(fd, "	lookat 0.0000 0.0000 0.0000\n");
	fprintf(fd, "	head 0.0000\n");
	fprintf(fd, "	pich 0.0000\n");
	fprintf(fd, "	ortho 1\n");
	fprintf(fd, "	zoom2 2.0000\n");
	fprintf(fd, "	amb 0.250 0.250 0.250\n}\nMaterial ");
	std::string pngErr;
	if (!outputTex(FPath, FName, fd, &pngErr)) {
		fclose(fd);
		return SetError(error, pngErr.empty() ? "Failed to save texture PNG" : pngErr);
	}
	outputMesh(fd);
	fprintf(fd, "EOF");
	fclose(fd);
	return true;
}

//======================================================================
//
//		Texture出力
//
//		TextureデータをMQOフォーマットで出力します
//======================================================================
bool ModelExportContext::outputTex(const std::string& FPath, const std::string& FName, FILE* fd, std::string* error)
{
	int	count = 0;

	if (fd == NULL) return false;
	fprintf(fd, "%lu {\n", m_model.m_Materials.Count);
	CMaterial* pMaterial = (CMaterial*)m_model.m_Materials.Top();
	while (pMaterial != NULL)
	{
		char suffix[16];
		snprintf(suffix, sizeof(suffix), "%02d.png", count);
		const std::string texpath = FPath + suffix;
		fprintf(fd, "    \"texture%s%02d\" col(1.000 1.000 1.000 1.000)", FName.c_str(), count);
		fprintf(fd, " dif(1.000) amb(0.250) emi(0.250) spc(0.000) power(5.00) tex(\"%s%02d.png\")\n", FName.c_str(), count);
		if (!SaveTextureToPNG(texpath.c_str(), pMaterial->GetTextureData())) {
			if (error) *error = "Failed to save texture PNG: " + texpath;
			return false;
		}
		pMaterial = (CMaterial*)pMaterial->Next;
		count++;
	}
	fprintf(fd, "}\n");
	return true;
}

//======================================================================
//
//		メッシュカウント
//
//		パーツ番号を持つメッシュデータをカウントする
//
//======================================================================
int ModelExportContext::countParts(int partsNo)
{
	int numParts = 0;

	if (partsNo < 1 || partsNo>6) return false;
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL)
	{
		if (pMesh->m_PartsNo != partsNo) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		numParts++;
		pMesh = (CMesh*)pMesh->Next;
	}
	return numParts;
}

//======================================================================
//
//		メッシュ出力
//
//		メッシュデータをMQOフォーマットで出力します
//
//======================================================================
bool ModelExportContext::outputMesh(FILE* fd)
{
	char objname[6][32] = {
		"sdef:Face","sdef:Head","sdef:Body", "sdef:Hand", "sdef:Leg", "sdef:Foot" };
	if (fd == NULL) return false;
	//	Face出力
	if (countParts(1) > 0) {
		fprintf(fd, "Object \"%s\" {\n", objname[0]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 1, 2);
		fprintf(fd, "}\n");
	}
	//	Head出力
	if (countParts(2) > 0) {
		fprintf(fd, "Object \"%s\" {\n", objname[1]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 2, 2);
		fprintf(fd, "}\n");
	}
	//	Body出力
	if (countParts(3) > 0) {
		fprintf(fd, "Object \"%s\" {\n", objname[2]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 3, 2);
		fprintf(fd, "}\n");
	}
	//	Hands出力
	if (countParts(4) > 0) {
		// 右手出力
		fprintf(fd, "Object \"%sR\" {\n", objname[3]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 4, 0);
		fprintf(fd, "}\n");
		// 左手出力
		fprintf(fd, "Object \"%sL\" {\n", objname[3]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 4, 1);
		fprintf(fd, "}\n");
	}
	//	Legs出力
	if (countParts(5) > 0) {
		fprintf(fd, "Object \"%s\" {\n", objname[4]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 5, 2);
		fprintf(fd, "}\n");
	}
	//	foots出力
	if (countParts(6) > 0) {
		// 右手出力
		fprintf(fd, "Object \"%sR\" {\n", objname[5]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 6, 0);
		fprintf(fd, "}\n");
		// 左手出力
		fprintf(fd, "Object \"%sL\" {\n", objname[5]);
		fprintf(fd, "    visible 15\n    locking 0\n    shading 1\n   facet 59.5\n    color 0.898 0.498 0.698\n   color_type 0\n");
		outputVerFace(fd, 6, 1);
		fprintf(fd, "}\n");
	}
	return true;
}

//======================================================================
//
//		Vertex及びFace出力
//
//		Vertex及びFaceをMQOフォーマットで出力します
//
//======================================================================
bool ModelExportContext::outputVerFace(FILE* fd, int partsNo, int type)
{
	int verNum = 0, faceNum = 0, vCnt, fCnt;

	if (fd == NULL) return false;
	if (partsNo < 1 || partsNo>6) return false;
	CMesh* pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL)
	{
		if (pMesh->m_PartsNo != partsNo) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		if (type == 0 && pMesh->m_FlipFlag == true) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		if (type == 1 && pMesh->m_FlipFlag == false) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		verNum += pMesh->m_NumVertices;
		faceNum += pMesh->m_NumFaces;
		pMesh = (CMesh*)pMesh->Next;
	}
	vCnt = 0;
	fprintf(fd, "vertex %d {\n", verNum);
	pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL)
	{
		if (pMesh->m_PartsNo != partsNo) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		if (type == 0 && pMesh->m_FlipFlag == true) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		if (type == 1 && pMesh->m_FlipFlag == false) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		int			indx1,indx2;
		D3DXMATRIX	mat,mat1,mat2;
		CUSTOMVERTEX* pV1, * pV2;
		D3DXMatrixIdentity(&mat);
		pV1 = pMesh->m_pCPUVertices;
		pV2 = pMesh->m_pCPUVertices2;
		for (unsigned int i = 0; i < pMesh->m_NumVertices; i++, pV1++, pV2++) {
			indx1 = pV1->indx; if (indx1 > pMesh->m_mBoneNum || indx1 < 0) indx1 = 0;
			indx2 = pV2->indx; if (indx2 > pMesh->m_mBoneNum || indx2 < 0) indx2 = 0;
			// MQO 出力は旧来のバインドポーズ基準（DynamicTransform を経由しないため、
			// DynamicTransform 相当のルート変換 m_mRootTransform(MirrorY) を明示的に掛ける）。
			// Export API (ExportMqo) もこのバインドポーズ輸出をそのまま踏襲する。
			mat1 = m_model.m_Bones[pMesh->m_pBoneTbl[indx1]].m_mInvTrans * m_model.m_Bones[pMesh->m_pBoneTbl[indx1]].m_mWorld * m_model.m_mRootTransform * pV1->b1;
			mat2 = m_model.m_Bones[pMesh->m_pBoneTbl[indx2]].m_mInvTrans * m_model.m_Bones[pMesh->m_pBoneTbl[indx2]].m_mWorld * m_model.m_mRootTransform * pV2->b1;
			mat = mat1 + mat2;
			D3DXVECTOR4 pos(pV1->p.x, pV1->p.y, pV1->p.z,1.0);
			D3DXVec4Transform(&pos, &pos, &mat);
			pos.x *= 100.0f;
			pos.y *= 100.0f;
			pos.z *= 100.0f;
			fprintf(fd, "        %4.4f %4.4f %4.4f\n", pos.x, pos.y, pos.z);
		}
		vCnt += pMesh->m_NumVertices;
		pMesh = (CMesh*)pMesh->Next;
	}
	fprintf(fd, "\t}\n");
	fCnt = vCnt = 0;
	fprintf(fd, "face %d {\n", faceNum);
	pMesh = (CMesh*)m_model.m_Meshs.Top();
	while (pMesh != NULL)
	{
		if (pMesh->m_PartsNo != partsNo) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		if (type == 0 && pMesh->m_FlipFlag == true) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		if (type == 1 && pMesh->m_FlipFlag == false) {
			pMesh = (CMesh*)pMesh->Next; continue;
		}
		WORD* pI, * pIndex;
		int				i1, i2, i3, t1, t2, t3;
		CUSTOMVERTEX* pV;
		pIndex = pMesh->m_pCPUIndices;
		pV = pMesh->m_pCPUVertices;
		CStream* pStream = (CStream*)pMesh->m_Streams.Top();
		while (pStream != NULL) {
			pI = pIndex + pStream->GetIndexStart();
			if (pStream->m_PrimitiveType == ewhm::Topology::TriangleStrip) {
				i1 = *pI++; i2 = *pI++;
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i3 = *pI++;
					if (i % 2) {
						if (pMesh->m_FlipFlag) {
							t1 = i3; t2 = i2; t3 = i1;
						}
						else {
							t1 = i1; t2 = i2; t3 = i3;
						}
					}
					else {
						if (pMesh->m_FlipFlag) {
							t1 = i1; t2 = i2; t3 = i3;
						}
						else {
							t1 = i3; t2 = i2; t3 = i1;
						}
					}
					fprintf(fd, "\t\t3 V(%3d %3d %3d) M(%2d) UV(%1.5f %1.5f %1.5f %1.5f %1.5f %1.5f)\n",
						t1 + vCnt, t2 + vCnt, t3 + vCnt, pStream->m_texNo,
						(pV + t1)->u, (pV + t1)->v, (pV + t2)->u,
						(pV + t2)->v, (pV + t3)->u, (pV + t3)->v);
					i1 = i2; i2 = i3;
				}
			}
			else if (pStream->m_PrimitiveType == ewhm::Topology::TriangleList) {
				for (unsigned int i = 0; i < pStream->GetFaceCount(); i++) {
					i1 = *pI++; i2 = *pI++; i3 = *pI++;
					if (pMesh->m_FlipFlag) {
						t1 = i1; t2 = i2; t3 = i3;
					}
					else {
						t1 = i3; t2 = i2; t3 = i1;
					}
					fprintf(fd, "\t\t3 V(%3d %3d %3d) M(%2d) UV(%1.5f %1.5f %1.5f %1.5f %1.5f %1.5f)\n",
						t1 + vCnt, t2 + vCnt, t3 + vCnt, pStream->m_texNo,
						(pV + t1)->u, (pV + t1)->v, (pV + t2)->u,
						(pV + t2)->v, (pV + t3)->u, (pV + t3)->v);
				}
			}
			fCnt += pStream->GetFaceCount();
			pStream = (CStream*)pStream->Next;
		}
		vCnt += pMesh->m_NumVertices;
		//fCnt += pMesh->m_NumFaces;
		pMesh = (CMesh*)pMesh->Next;
	}
	(void)fCnt;
	fprintf(fd, "\t}\n");
	return true;
}
