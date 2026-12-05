// Simplified Chinese bot surnames (zhCN): the client shows "Name Surname", so these are epithets a mainland player would add,
// in Simplified characters without blanks: WoW CN slang (欧皇, 非酋, 老司机), internet memes (摸鱼侠, 打工人), food (干饭王)
// and wuxia (铁拳, 夜行者). Not consumed: bots may share a surname.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& SimplifiedChineseSurnames()
{
    static std::vector<Name> const names = {
        // ---- game slang ----------------------------------------------------------------------------------------------------
        { "欧皇", kAny }, { "非酋", kAny }, { "老司机", kAny }, { "大腿", kAny }, { "萌新", kAny },
        { "划水王", kAny }, { "灭团王", kAny }, { "拉怪王", kAny }, { "补刀侠", kAny }, { "复活币", kAny },
        { "装备党", kAny }, { "肝帝", kAny }, { "氪金王", kAny }, { "零氪党", kAny }, { "开荒团", kAny },
        { "毕业装", kAny }, { "工具人", kAny }, { "背锅侠", kAny }, { "带飞王", kAny }, { "躺赢党", kAny },
        // ---- internet memes and everyday -----------------------------------------------------------------------------------
        { "摸鱼侠", kAny }, { "打工人", kAny }, { "夜猫子", kAny }, { "咸鱼", kAny }, { "锦鲤", kAny },
        { "社畜", kAny }, { "躺平", kAny }, { "佛系", kAny }, { "柠檬精", kAny }, { "吃瓜群众", kAny },
        { "杠精", kAny }, { "戏精", kAny }, { "学渣", kAny }, { "学霸", kAny }, { "宅男", kMale },
        { "宅女", kFemale }, { "暖男", kMale }, { "女汉子", kFemale }, { "起床困难", kAny }, { "熬夜冠军", kAny },
        // ---- food ---------------------------------------------------------------------------------------------------------
        { "干饭王", kAny }, { "火锅控", kAny }, { "奶茶控", kAny }, { "烧烤摊", kAny }, { "煎饼果子", kAny },
        { "小龙虾", kAny }, { "螺蛳粉", kAny }, { "辣条", kAny }, { "包子铺", kAny }, { "饺子馆", kAny },
        { "臭豆腐", kAny }, { "麻辣烫", kAny }, { "肉夹馍", kAny }, { "糖葫芦", kAny }, { "大白兔", kAny },
        // ---- wuxia and heroic ---------------------------------------------------------------------------------------------
        { "铁拳", kAny }, { "夜行者", kAny }, { "独孤剑", kAny }, { "风清扬", kAny }, { "追风", kAny },
        { "破军", kAny }, { "寒霜", kAny }, { "烈焰", kAny }, { "青龙", kAny }, { "白虎", kAny },
        { "朱雀", kAny }, { "玄武", kAny }, { "孤狼", kAny }, { "无影手", kAny }, { "金刚", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
