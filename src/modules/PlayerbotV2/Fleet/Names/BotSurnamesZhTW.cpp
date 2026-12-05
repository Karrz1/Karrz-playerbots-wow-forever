// Traditional Chinese bot surnames (zhTW): the client shows "Name Surname", so these are epithets a Taiwanese player would add,
// in Traditional characters without blanks: Taiwanese game and PTT slang (雷包, 肝帝, 課長), night-market food (珍奶控, 鹹酥雞)
// and folk / wuxia ones (虎姑婆, 鐵拳). Written on its own, not converted from the zhCN list. Not consumed: bots may share one.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& TraditionalChineseSurnames()
{
    static std::vector<Name> const names = {
        // ---- game and PTT slang --------------------------------------------------------------------------------------------
        { "雷包", kAny }, { "肝帝", kAny }, { "課長", kAny }, { "歐洲人", kAny }, { "非洲人", kAny },
        { "邊緣人", kAny }, { "魯蛇", kAny }, { "溫拿", kAny }, { "鄉民", kAny }, { "大大", kAny },
        { "神隊友", kAny }, { "豬隊友", kAny }, { "嘴砲王", kAny }, { "團滅王", kAny }, { "噴裝王", kAny },
        { "補師大大", kAny }, { "坦克大大", kAny }, { "拉怪王", kAny }, { "掛網仔", kAny }, { "爆肝人", kAny },
        // ---- everyday ------------------------------------------------------------------------------------------------------
        { "阿宅", kAny }, { "宅男", kMale }, { "宅女", kFemale }, { "暖男", kMale }, { "女神", kFemale },
        { "夜貓子", kAny }, { "厭世", kAny }, { "佛系", kAny }, { "小確幸", kAny }, { "小資族", kAny },
        { "上班族", kAny }, { "爆肝族", kAny }, { "懶骨頭", kAny }, { "賴床王", kAny }, { "很會吃", kAny },
        // ---- night market ------------------------------------------------------------------------------------------------
        { "珍奶控", kAny }, { "鹹酥雞", kAny }, { "雞排", kAny }, { "滷肉飯", kAny }, { "蚵仔煎", kAny },
        { "臭豆腐", kAny }, { "大腸包小腸", kAny }, { "胡椒餅", kAny }, { "肉圓", kAny }, { "車輪餅", kAny },
        { "豆花", kAny }, { "芋圓", kAny }, { "牛肉麵", kAny }, { "鳳梨酥", kAny }, { "半糖去冰", kAny },
        // ---- folk and wuxia ------------------------------------------------------------------------------------------------
        { "虎姑婆", kAny }, { "媽祖", kAny }, { "土地公", kAny }, { "鍾馗", kAny }, { "布袋戲", kAny },
        { "鐵拳", kAny }, { "夜行者", kAny }, { "獨孤劍", kAny }, { "追風", kAny }, { "破軍", kAny },
        { "寒霜", kAny }, { "烈焰", kAny }, { "孤狼", kAny }, { "無影手", kAny }, { "青龍", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
