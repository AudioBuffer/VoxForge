// 内置多语言表 + 语言包完整性校验
//
// 唯一事实来源：kKeys[] 列出全部原生文案 key（界面按钮 + 告警）。
// 内置 zh/en/ja/ko/th；扩展包 (.vsfg) 只需覆盖缺口。
#pragma once
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "vsfg.h"

namespace vx {

// ---- 全部必须翻译的 key ----
inline const std::vector<std::string>& i18nKeys() {
    static const std::vector<std::string> k = {
        // 告警
        "msg_unit_mismatch", "msg_multi_special", "msg_range_pitch",
        "msg_order_point", "msg_dur_short",
        // 界面按钮
        "btn_ok", "btn_cancel", "btn_play", "btn_stop", "btn_save",
        "btn_load", "btn_import", "btn_close", "btn_apply", "btn_reset",
        // 状态
        "stt_ready", "stt_rendering", "stt_done", "stt_error",
        "stt_lang_incomplete",
    };
    return k;
}

struct LangTable {
    LangTable() = default;
    LangTable(std::initializer_list<std::pair<const char*, const char*>> items, const char* lid) : id(lid) {
        for (const auto& kv2 : items) kv[kv2.first] = kv2.second;
    }
    std::map<std::string, std::string> kv;
    std::string id = "zh";

    const std::string& get(const std::string& key, const std::string& fallback) const {
        auto it = kv.find(key);
        return it != kv.end() ? it->second : fallback;
    }
    bool has(const std::string& key) const { return kv.count(key) > 0; }
};

inline LangTable builtinZh() {
    return LangTable({{"msg_unit_mismatch", "该行秒与毫秒不对应 已修改 原值为"},
            {"msg_multi_special", "一个控制点有多个特殊参数，只允许一个"},
            {"msg_range_pitch", "音高超出 20~2000Hz"},
            {"msg_order_point", "控制点位置比上一行小"},
            {"msg_dur_short", "发音时长过短"},
            {"btn_ok", "确定"}, {"btn_cancel", "取消"}, {"btn_play", "播放"},
            {"btn_stop", "停止"}, {"btn_save", "保存"}, {"btn_load", "载入"},
            {"btn_import", "导入"}, {"btn_close", "关闭"}, {"btn_apply", "应用"},
            {"btn_reset", "重置"}, {"stt_ready", "就绪"}, {"stt_rendering", "渲染中"},
            {"stt_done", "完成"}, {"stt_error", "出错"},
            {"stt_lang_incomplete", "语言包不完整"}}, "zh");
}

inline LangTable builtinEn() {
    return LangTable({{"msg_unit_mismatch", "seconds/ms mismatch, fixed to ms, original="},
            {"msg_multi_special", "multiple special params on one point; only one allowed"},
            {"msg_range_pitch", "pitch out of 20~2000 Hz"},
            {"msg_order_point", "control point earlier than previous"},
            {"msg_dur_short", "duration too short"},
            {"btn_ok", "OK"}, {"btn_cancel", "Cancel"}, {"btn_play", "Play"},
            {"btn_stop", "Stop"}, {"btn_save", "Save"}, {"btn_load", "Load"},
            {"btn_import", "Import"}, {"btn_close", "Close"}, {"btn_apply", "Apply"},
            {"btn_reset", "Reset"}, {"stt_ready", "Ready"}, {"stt_rendering", "Rendering"},
            {"stt_done", "Done"}, {"stt_error", "Error"},
            {"stt_lang_incomplete", "Language pack incomplete"}}, "en");
}

inline LangTable builtinJa() {
    return LangTable({{"msg_unit_mismatch", "秒とミリ秒が不一致のため修正しました 元の値="},
            {"msg_multi_special", "1つの制御点に複数の特殊パラメータがあります"},
            {"msg_range_pitch", "音高が 20~2000Hz の範囲外です"},
            {"msg_order_point", "制御点の位置が前の行より小さい"},
            {"msg_dur_short", "発音時間が短すぎます"},
            {"btn_ok", "OK"}, {"btn_cancel", "キャンセル"}, {"btn_play", "再生"},
            {"btn_stop", "停止"}, {"btn_save", "保存"}, {"btn_load", "読み込み"},
            {"btn_import", "インポート"}, {"btn_close", "閉じる"}, {"btn_apply", "適用"},
            {"btn_reset", "リセット"}, {"stt_ready", "準備完了"}, {"stt_rendering", "レンダリング中"},
            {"stt_done", "完了"}, {"stt_error", "エラー"},
            {"stt_lang_incomplete", "言語パックが不完全です"}}, "ja");
}

inline LangTable builtinKo() {
    return LangTable({{"msg_unit_mismatch", "초/밀리초 불일치로 수정했습니다 원래값="},
            {"msg_multi_special", "한 제어점에 특수 매개변수가 여러 개 있습니다"},
            {"msg_range_pitch", "음높이가 20~2000Hz 범위를 벗어났습니다"},
            {"msg_order_point", "제어점 위치가 이전 줄보다 작습니다"},
            {"msg_dur_short", "발음 길이가 너무 짧습니다"},
            {"btn_ok", "확인"}, {"btn_cancel", "취소"}, {"btn_play", "재생"},
            {"btn_stop", "정지"}, {"btn_save", "저장"}, {"btn_load", "불러오기"},
            {"btn_import", "가져오기"}, {"btn_close", "닫기"}, {"btn_apply", "적용"},
            {"btn_reset", "초기화"}, {"stt_ready", "준비"}, {"stt_rendering", "렌더링 중"},
            {"stt_done", "완료"}, {"stt_error", "오류"},
            {"stt_lang_incomplete", "언어 팩이 불완전합니다"}}, "ko");
}

inline LangTable builtinTh() {
    return LangTable({{"msg_unit_mismatch", "วินาที/มิลลิวินาทีไม่ตรงกัน แก้ไขเป็นมิลลิวินาที ค่าเดิม="},
            {"msg_multi_special", "จุดควบคุมมีพารามิเตอร์พิเศษหลายตัว"},
            {"msg_range_pitch", "ระดับเสียงอยู่นอกช่วง 20~2000Hz"},
            {"msg_order_point", "ตำแหน่งจุดควบคุมน้อยกว่าบรรทัดก่อน"},
            {"msg_dur_short", "ระยะเวลาออกเสียงสั้นเกินไป"},
            {"btn_ok", "ตกลง"}, {"btn_cancel", "ยกเลิก"}, {"btn_play", "เล่น"},
            {"btn_stop", "หยุด"}, {"btn_save", "บันทึก"}, {"btn_load", "โหลด"},
            {"btn_import", "นำเข้า"}, {"btn_close", "ปิด"}, {"btn_apply", "ใช้"},
            {"btn_reset", "รีเซ็ต"}, {"stt_ready", "พร้อม"}, {"stt_rendering", "กำลังเรนเดอร์"},
            {"stt_done", "เสร็จ"}, {"stt_error", "ข้อผิดพลาด"},
            {"stt_lang_incomplete", "ชุดภาษาไม่สมบูรณ์"}}, "th");
}

inline LangTable builtinFor(const std::string& id) {
    if (id == "en") return builtinEn();
    if (id == "ja") return builtinJa();
    if (id == "ko") return builtinKo();
    if (id == "th") return builtinTh();
    return builtinZh();
}

// 统计缺失 key
inline std::vector<std::string> missingKeys(const std::map<std::string, std::string>& kv) {
    std::vector<std::string> miss;
    for (const auto& k : i18nKeys())
        if (!kv.count(k)) miss.push_back(k);
    return miss;
}

}  // namespace vx
