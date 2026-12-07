// 内置多语言表：一行一条，五语并列
// 列顺序: key, zh, en, ja, ko, th
#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "vsfg.h"

namespace vx {

// 全部必须翻译的原生文案（GUI + 告警）
// 顺序即列顺序
inline const char* kLangRows[][6] = {
    // ---------- 告警 ----------
    {"msg_unit_mismatch", "该行秒与毫秒不对应 已修改 原值为", "seconds/ms mismatch, fixed to ms, original=",
     "秒とミリ秒が不一致のため修正しました 元の値=", "초/밀리초 불일치로 수정했습니다 원래값=",
     "วินาที/มิลลิวินาทีไม่ตรงกัน แก้ไขเป็นมิลลิวินาที ค่าเดิม="},
    {"msg_multi_special", "一个控制点有多个特殊参数，只允许一个", "multiple special params on one point",
     "1つの制御点に複数の特殊パラメータ", "한 제어점에 특수 매개변수가 여러 개", "จุดควบคุมมีพารามิเตอร์พิเศษหลายตัว"},
    {"msg_range_pitch", "音高超出 20~2000Hz", "pitch out of 20~2000 Hz", "音高が 20~2000Hz の範囲外",
     "음높이가 20~2000Hz 범위를 벗어남", "ระดับเสียงอยู่นอกช่วง 20~2000Hz"},
    {"msg_order_point", "控制点位置比上一行小", "control point earlier than previous", "制御点の位置が前の行より小さい",
     "제어점 위치가 이전 줄보다 작음", "ตำแหน่งจุดควบคุมน้อยกว่าบรรทัดก่อน"},
    {"msg_dur_short", "发音时长过短", "duration too short", "発音時間が短すぎます", "발음 길이가 너무 짧음",
     "ระยะเวลาออกเสียงสั้นเกินไป"},
    // ---------- 菜单 ----------
    {"menu_file", "文件", "File", "ファイル", "파일", "ไฟล์"},
    {"menu_edit", "编辑", "Edit", "編集", "편집", "แก้ไข"},
    {"menu_view", "视图", "View", "表示", "보기", "มุมมอง"},
    {"menu_track", "轨道", "Track", "トラック", "트랙", "แทร็ก"},
    {"menu_synth", "合成", "Synthesize", "合成", "합성", "สังเคราะห์"},
    {"menu_tools", "工具", "Tools", "ツール", "도구", "เครื่องมือ"},
    {"menu_help", "帮助", "Help", "ヘルプ", "도움말", "ช่วยเหลือ"},
    // ---------- 工具栏 / 按钮 ----------
    {"btn_ok", "确定", "OK", "OK", "확인", "ตกลง"},
    {"btn_cancel", "取消", "Cancel", "キャンセル", "취소", "ยกเลิก"},
    {"btn_play", "播放", "Play", "再生", "재생", "เล่น"},
    {"btn_stop", "停止", "Stop", "停止", "정지", "หยุด"},
    {"btn_pause", "暂停", "Pause", "一時停止", "일시정지", "หยุดชั่วคราว"},
    {"btn_record", "录制", "Record", "録音", "녹음", "บันทึกเสียง"},
    {"btn_save", "保存", "Save", "保存", "저장", "บันทึก"},
    {"btn_save_as", "另存为", "Save As", "名前を付けて保存", "다른 이름으로 저장", "บันทึกเป็น"},
    {"btn_open", "打开", "Open", "開く", "열기", "เปิด"},
    {"btn_load", "载入", "Load", "読み込み", "불러오기", "โหลด"},
    {"btn_import", "导入", "Import", "インポート", "가져오기", "นำเข้า"},
    {"btn_export", "导出", "Export", "エクスポート", "내보내기", "ส่งออก"},
    {"btn_close", "关闭", "Close", "閉じる", "닫기", "ปิด"},
    {"btn_apply", "应用", "Apply", "適用", "적용", "ใช้"},
    {"btn_reset", "重置", "Reset", "リセット", "초기화", "รีเซ็ต"},
    {"btn_undo", "撤销", "Undo", "元に戻す", "실행 취소", "เลิกทำ"},
    {"btn_redo", "重做", "Redo", "やり直す", "다시 실행", "ทำซ้ำ"},
    {"btn_delete", "删除", "Delete", "削除", "삭제", "ลบ"},
    {"btn_add", "添加", "Add", "追加", "추가", "เพิ่ม"},
    {"btn_remove", "移除", "Remove", "削除", "제거", "เอา"}, 
    // ---------- 面板 / 标签 ----------
    {"lbl_track_list", "轨道列表", "Tracks", "トラック一覧", "트랙 목록", "รายการแทร็ก"},
    {"lbl_piano_roll", "钢琴卷帘", "Piano Roll", "ピアノロール", "피아노 롤", "เปียโนโรล"},
    {"lbl_lyrics", "歌词", "Lyrics", "歌詞", "가사", "เนื้อเพลง"},
    {"lbl_phonemes", "音素", "Phonemes", "音素", "음소", "หน่วยเสียง"},
    {"lbl_pitch", "音高", "Pitch", "音高", "음높이", "ระดับเสียง"},
    {"lbl_formant", "共振峰", "Formants", "フォルマント", "포먼트", "ฟอร์แมนต์"},
    {"lbl_volume", "音量", "Volume", "音量", "볼륨", "ระดับเสียง"},
    {"lbl_pan", "声像", "Pan", "パン", "패닝", "แพน"},
    {"lbl_mute", "静音", "Mute", "ミュート", "음소거", "ปิดเสียง"},
    {"lbl_solo", "独奏", "Solo", "ソロ", "솔로", "โซโล"},
    {"lbl_tempo", "速度", "Tempo", "テンポ", "템포", "จังหวะ"},
    {"lbl_voice", "声线", "Voice", "音声", "음성", "เสียง"},
    {"lbl_timbre", "音色", "Timbre", "音色", "음색", "เสียงร้อง"},
    {"lbl_settings", "设置", "Settings", "設定", "설정", "การตั้งค่า"},
    {"lbl_language", "语言", "Language", "言語", "언어", "ภาษา"},
    {"lbl_about", "关于", "About", "このアプリについて", "정보", "เกี่ยวกับ"},
    // ---------- 设置项 ----------
    {"set_audio_device", "音频设备", "Audio Device", "オーディオデバイス", "오디오 장치", "อุปกรณ์เสียง"},
    {"set_sample_rate", "采样率", "Sample Rate", "サンプルレート", "샘플레이트", "อัตราสุ่ม"},
    {"set_buffer", "缓冲大小", "Buffer Size", "バッファサイズ", "버퍼 크기", "ขนาดบัฟเฟอร์"},
    {"set_theme", "主题", "Theme", "テーマ", "테마", "ธีม"},
    {"set_shortcuts", "快捷键", "Shortcuts", "ショートカット", "단축키", "ปุ่มลัด"},
    // ---------- 状态 ----------
    {"stt_ready", "就绪", "Ready", "準備完了", "준비", "พร้อม"},
    {"stt_rendering", "渲染中", "Rendering", "レンダリング中", "렌더링 중", "กำลังเรนเดอร์"},
    {"stt_done", "完成", "Done", "完了", "완료", "เสร็จ"},
    {"stt_error", "出错", "Error", "エラー", "오류", "ข้อผิดพลาด"},
    {"stt_lang_incomplete", "语言包不完整", "Language pack incomplete", "言語パックが不完全",
     "언어 팩이 불완전", "ชุดภาษาไม่สมบูรณ์"},
    {"stt_saved", "已保存", "Saved", "保存しました", "저장됨", "บันทึกแล้ว"},
    {"stt_playing", "播放中", "Playing", "再生中", "재생 중", "กำลังเล่น"},
    {"stt_no_audio", "无音频输出", "No audio output", "音声出力なし", "오디오 출력 없음", "ไม่มีสัญญาณเสียง"},
    // ---------- 对话框 ----------
    {"dlg_confirm_exit", "确定退出？未保存的更改会丢失", "Exit? Unsaved changes will be lost",
     "終了しますか？未保存の変更は失われます", "종료하시겠습니까? 저장하지 않은 변경은 사라집니다",
     "ออกหรือไม่? การเปลี่ยนแปลงที่ยังไม่บันทึกจะหายไป"},
    {"dlg_overwrite", "文件已存在，是否覆盖？", "File exists. Overwrite?", "ファイルが存在します。上書きしますか？",
     "파일이 이미 있습니다. 덮어쓸까요?", "ไฟล์มีอยู่แล้ว เขียนทับหรือไม่?"},
    {"dlg_lang_load", "语言包支持不全，是否加载？", "Pack incomplete. Load anyway?",
     "言語パックが不完全です。読み込みますか？", "언어 팩이 불완전합니다. 불러올까요?",
     "ชุดภาษาไม่สมบูรณ์ จะโหลดหรือไม่?"},
    {"dlg_import_pack", "导入语言包", "Import language pack", "言語パックをインポート",
     "언어 팩 가져오기", "นำเข้าชุดภาษา"},
    // ---------- 快捷键描述 ----------
    {"sc_play", "播放 / 暂停", "Play / Pause", "再生 / 一時停止", "재생 / 일시정지", "เล่น / หยุดชั่วคราว"},
    {"sc_save", "保存工程", "Save project", "プロジェクトを保存", "프로젝트 저장", "บันทึกโปรเจกต์"},
    {"sc_undo", "撤销", "Undo", "元に戻す", "실행 취소", "เลิกทำ"},
    {"sc_delete", "删除所选", "Delete selection", "選択を削除", "선택 삭제", "ลบที่เลือก"},
};

inline std::size_t i18nKeyCount() { return sizeof(kLangRows) / sizeof(kLangRows[0]); }

inline std::vector<std::string> i18nKeys() {
    std::vector<std::string> v;
    v.reserve(i18nKeyCount());
    for (std::size_t i = 0; i < i18nKeyCount(); ++i) v.emplace_back(kLangRows[i][0]);
    return v;
}

// 语言 id -> 列号
inline int langColumn(const std::string& id) {
    if (id == "en") return 2;
    if (id == "ja") return 3;
    if (id == "ko") return 4;
    if (id == "th") return 5;
    return 1;   // zh
}

inline vx::LangPack builtinPack(const std::string& id) {
    vx::LangPack p;
    p.id = id;
    const int col = langColumn(id);
    for (std::size_t i = 0; i < i18nKeyCount(); ++i)
        p.strings[kLangRows[i][0]] = kLangRows[i][col];
    return p;
}

inline const vx::LangPack& builtinFor(const std::string& id) {
    static std::map<std::string, vx::LangPack> cache;
    auto it = cache.find(id);
    if (it == cache.end()) it = cache.emplace(id, builtinPack(id)).first;
    return it->second;
}

inline std::vector<std::string> missingKeys(const std::map<std::string, std::string>& kv) {
    std::vector<std::string> miss;
    for (std::size_t i = 0; i < i18nKeyCount(); ++i)
        if (!kv.count(kLangRows[i][0])) miss.emplace_back(kLangRows[i][0]);
    return miss;
}

}  // namespace vx
