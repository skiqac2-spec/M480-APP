#!/usr/bin/env python3
"""샘플 게임 파일 목록 -> files_fragment.in (M480Web 내 파일함용)"""
import os
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
root = "sample/games/starshard"
desc = {"game.txt": "게임 설정", "data": "RPG 자료", "script": "이야기 스크립트", "chara": "인물 그림", "bg": "배경 그림", "enemy": "적 그림", "bgm": "배경 음악", "se": "효과음"}
skip = ("cache", )
lines = ["@M480Novel\tM480 노벨 엔진 1.0 (비주얼노벨 + 드래곤퀘스트식 전투, 그림·스크립트 바꿔 쓰기)\t2026-12-01 새로 나옴 + 샘플 '별조각 이야기'",
         "M480Novel/M480Novel.exe\t-\t엔진 실행 파일 (게임 폴더와 함께 저장 카드에)",
         "M480Novel/M480Novel.cab\t-\t설치 파일 (시작 메뉴 바로 가기)",
         "../M480Novel/README.txt\t-\t사용 설명서 (조작·저장)\tM480Novel/README.txt",
         "../M480Novel/만들기 안내.txt\t-\t내 게임 만드는 법 (그림 규격·스크립트 명령)\tM480Novel/만들기 안내.txt"]
for dp, dn, fn in sorted(os.walk(root)):
    dn[:] = sorted(d for d in dn if d not in skip)
    for f in sorted(fn):
        if f.endswith(".sav") or f in ("error.txt",): continue
        p = os.path.join(dp, f); rel = os.path.relpath(p, root)
        top = rel.split(os.sep)[0]
        lines.append(f"../M480Novel/{p}\t-\t샘플: {desc.get(top, '')}\tM480Novel/games/starshard/{rel.replace(os.sep, '/')}")
open("files_fragment.in", "w", encoding="utf-8").write("\n".join(lines) + "\n")
print(len(lines) - 1, "files")
