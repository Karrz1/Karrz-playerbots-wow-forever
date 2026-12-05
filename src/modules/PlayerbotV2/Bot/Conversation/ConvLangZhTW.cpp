// The conversation in Traditional Chinese (zhTW): Taiwanese game chat in Traditional characters, casual, with 喔/啦/欸 and
// 3Q, written on its own rather than converted from zhCN. Place and class names are the official zhTW client names. Chinese has
// no spaces between words, so keywords match anywhere in the line (LangData::substring). No Latin-letter or digit keywords
// (other than "3q", matched after lower-casing): with substring matching they would fire inside English words.

#include "ConvLang.h"

namespace Playerbot::V2::ConvData {

namespace {

Pools const& PoolsZhTW(ConvIntent intent, int variant)
{
    static Pools const how = {
        { "還好", "不錯", "活著", "普普" },
        { "還不錯啊，你咧？", "很好喔", "還可以，{doing}", "普普通通，{doing}", "還行啦" },
        { "超好的，謝謝關心！你咧？", "不錯喔，{doing}。你呢？", "超讚，謝啦 :)" } };
    static Pools const from = {
        { "這附近", "{zone}", "說不上來，現在在{zone}" },
        { "現在在{zone}", "就這附近，現在在{zone}", "到處跑，現在在{zone}" },
        { "在地的{cls}一隻，現在在{zone}", "到處跑啦，現在在{zone}，你咧？", "常常在旅行，現在在{zone} :)" } };
    static Pools const where = {
        { "{zone}", "在{zone}", "{zone}這邊" },
        { "我在{zone}", "現在在{zone}", "在{zone}那邊", "目前在{zone}" },
        { "我在{zone}那邊喔 :)", "現在在{zone}，來找我！", "你可以在{zone}找到我" } };
    static Pools const level = {
        { "{lvl}", "{lvl} {cls}", "{lvl}等" },
        { "{lvl}等{cls}", "我{lvl}等{cls}", "{lvl}等{cls}，你咧？", "{lvl}等" },
        { "{lvl}等{cls}喔 :)", "{lvl}等{cls}，你呢？", "{lvl}等{cls}，還在練等" } };
    static Pools const cls = {
        { "{cls}", "{cls}，怎麼了？", "職業：{cls}" },
        { "我玩{cls}", "{cls}，{lvl}等", "{lvl}等{cls}", "在練{cls}" },
        { "{cls}喔 :) {lvl}等", "{cls}，超好玩！", "{cls}，超愛的" } };
    static Pools const doing = {
        { "{doing}", "沒幹嘛", "{doing}，怎樣？" },
        { "{doing}", "沒什麼，{doing}", "在{zone}{doing}", "{doing}，你咧？" },
        { "在{zone}{doing}，你咧？", "{doing}，蠻好玩的 :)", "{doing}，你在幹嘛？" } };
    static Pools const group_free = {
        { "好，邀", "好啊", "組" },
        { "好啊，邀我", "當然！送邀請", "不錯喔，邀我吧", "好啦，邀" },
        { "好啊，送個邀請給我 :)", "聽起來不錯，邀我就來", "樂意，送個邀請就好" } };
    static Pools const group_busy = {
        { "有團了", "在忙", "不行" },
        { "我已經有隊伍了，抱歉", "在跟隊伍跑", "現在在隊伍裡" },
        { "我已經有隊伍了，抱歉！下次喔 :)", "我在跟隊伍跑，等等再問我好嗎？" } };
    static Pools const group_too_high = {
        { "我太低了", "你等級高太多", "不了，等級差太多" },
        { "你等級比我高不少，抱歉", "我只會拖累你，等級差太多", "抱歉，等級差太大了" },
        { "抱歉，你等級高太多了，我會拖累你啦 :)", "你領先太多了，我會拖慢你，抱歉！" } };
    static Pools const group_not_now = {
        { "現在不行", "沒空", "等等" },
        { "現在不行，抱歉", "在忙別的，去不了", "等一下，現在不行" },
        { "現在不行，抱歉，晚點如何？:)", "現在去不了，過幾分鐘再問我好嗎？" } };
    static Pools const quest_have = {
        { "{quest}", "在解{quest}", "{quest}進行中" },
        { "我也在解{quest}", "在解{quest}，需要什麼？", "{quest}，你咧？" },
        { "我也在解{quest}，跟我說在哪我幫你 :)", "在解{quest}，說說你卡在哪" } };
    static Pools const quest_none = {
        { "什麼任務", "哪個", "叫什麼？" },
        { "什麼任務？", "哪個任務？", "任務叫什麼？" },
        { "當然，什麼任務？", "樂意，任務叫什麼？", "卡在哪？跟我說位置 :)" } };
    static Pools const trade_have = {
        { "{prof}", "我會{prof}", "{prof}，怎樣？" },
        { "我有{prof}", "我會{prof}，需要什麼？", "我做{prof}，你在找什麼？" },
        { "我有{prof}，需要什麼？", "{prof}，能幫就幫 :)", "{prof}，說說你要什麼！" } };
    static Pools const trade_none = {
        { "沒", "沒有", "無" },
        { "還沒有專業", "沒什麼，還在練等", "暫時沒有" },
        { "還沒有專業，抱歉！在練等啦 :)", "一個都還沒學，之後吧！" } };
    static Pools const guild_have = {
        { "{guild}", "在{guild}", "<{guild}>" },
        { "我在{guild}", "{guild}，你咧？", "<{guild}>的" },
        { "我在<{guild}>，都是好人 :)", "<{guild}>，你在找公會嗎？" } };
    static Pools const guild_none = {
        { "沒", "沒有", "無公會" },
        { "沒公會", "現在沒公會", "還沒有公會" },
        { "現在沒公會，你們有在收人嗎？:)", "還沒有公會，你知道好的嗎？" } };
    static Pools const name = {
        { "{self}", "{self}", "名字：{self}" },
        { "我叫{self}", "{self}，你咧？", "我的名字：{self}" },
        { "我叫{self}，幸會 :)", "{self}，你是？", "叫我{self}就好" } };
    static Pools const insult = {
        { "隨便你", "ok", "好喔" },
        { "喔好吧", "很過分欸", "知道了", "哇好喔" },
        { "這樣不太好吧", "沒必要吧", "好吧……算了 :)" } };
    static Pools const compliment = {
        { "ok", "3Q", "嗯" },
        { "謝謝！", "謝啦", "謝謝，你也是", "好開心" },
        { "哎呀謝謝 :)", "謝謝，你人真好！", "謝謝，你也很強 :)" } };
    static Pools const bye = {
        { "掰", "掰掰", "閃" },
        { "再見", "掰掰！", "回頭見", "下次見" },
        { "再見，保重 :)", "下次見！", "晚上愉快，掰掰！" } };
    static Pools const greet_known = {
        { "嗨", "安安", "嗨{sender}" },
        { "你好{sender}", "嗨{sender}！", "欸，怎麼了？", "{sender}安安" },
        { "{sender}你好！見到你真好 :)", "{sender}，隨時準備好", "你好{sender}，需要幫忙嗎？" } };
    static Pools const dir_here = {
        { "就在這", "已經到了", "這裡" },
        { "我就在這裡", "已經很近了，我也在這" },
        { "我就在這裡喔 :)", "快到了，我們在同一個區域" } };
    static Pools const dir = {
        { "{route}", "{dest}：{route}" },
        { "{dest}？{route}", "{route}", "{dest}：{route}" },
        { "{dest}：{route}", "{dest}？{route} :)", "{dest}：{route}。迷路了按M看地圖" } };
    static Pools const duel_yes = {
        { "好", "來啊", "來" },
        { "好，送吧", "好啊，來", "好啊，送決鬥", "好啊，為什麼不" },
        { "好，送吧 :)", "樂意，送決鬥", "好，祝你好運！" } };
    static Pools const duel_not_now = {
        { "不要", "現在不行", "在忙" },
        { "現在不行", "等等吧", "現在打不了，抱歉" },
        { "抱歉，現在不行，等等吧 :)", "現在打不了，等等再問我好嗎？" } };
    static Pools const duel_too_far = {
        { "不公平", "哈哈不要", "不公平啦" },
        { "等級差太多了", "這不公平，抱歉", "哈，不了，等級差太大" },
        { "抱歉，等級差太大，打起來不公平", "不公平啦，等級接近再打 :)" } };
    static Pools const duel_not_here = {
        { "這裡不行", "這裡打不了" },
        { "這裡不能決鬥", "在這裡面不行，抱歉" },
        { "抱歉，這裡不能決鬥喔 :)" } };
    static Pools const want_trade = {
        { "什麼", "換什麼", "有什麼" },
        { "你在找什麼？", "看情況，需要什麼？", "好，需要什麼？", "你想要什麼？" },
        { "當然，你在找什麼？", "樂意，需要什麼？", "你想換什麼？:)" } };
    static Pools const thanks = {
        { "沒事", "嗯", "ok" },
        { "不客氣", "不會", "隨時", "小事" },
        { "完全沒問題 :)", "隨時！", "不客氣，玩得開心" } };
    static Pools const not_a_bot = {
        { "哈哈不是", "不是啊？", "我像機器人嗎？", "你才是機器人" },
        { "哈哈不是，就在玩遊戲", "不是，怎麼了？", "哈哈不是", "不是，只是打字慢" },
        { "哈哈不是，普通玩家啦 :)", "不是！只是在享受遊戲", "不是，鍵盤前面是我本人 :)" } };
    static Pools const like_it = {
        { "還行", "嗯", "當然" },
        { "嗯，蠻好玩的", "喜歡", "還可以，玩得很開心", "嗯，玩很多" },
        { "嗯，玩得超開心 :)", "喜歡，有種懷舊的感覺", "真的好玩，你咧？" } };
    static Pools const help = {
        { "什麼", "怎樣", "嗯？" },
        { "什麼事？", "當然，需要什麼？", "怎麼了？", "嗯，什麼事？" },
        { "當然，需要什麼？:)", "能幫就幫，怎麼了？", "我能幫你什麼？" } };

    switch (intent)
    {
        case ConvIntent::Duel:
            return variant == int(DuelAnswer::Yes) ? duel_yes : variant == int(DuelAnswer::TooFar) ? duel_too_far
                 : variant == int(DuelAnswer::NotHere) ? duel_not_here : duel_not_now;
        case ConvIntent::WantTrade: return want_trade;
        case ConvIntent::Thanks: return thanks;
        case ConvIntent::AreYouBot: return not_a_bot;
        case ConvIntent::LikeIt: return like_it;
        case ConvIntent::Help: return help;
        case ConvIntent::HowAreYou: return how;
        case ConvIntent::WhereFrom: return from;
        case ConvIntent::WhereAreYou: return where;
        case ConvIntent::Level: return level;
        case ConvIntent::ClassSpec: return cls;
        case ConvIntent::WhatDoing: return doing;
        case ConvIntent::GroupInvite:
            return variant == int(GroupAnswer::InGroup) ? group_busy : variant == int(GroupAnswer::TooHigh) ? group_too_high
                 : variant == int(GroupAnswer::NotNow) ? group_not_now : group_free;
        case ConvIntent::QuestHelp: return variant ? quest_none : quest_have;
        case ConvIntent::Trade: return variant ? trade_none : trade_have;
        case ConvIntent::Guild: return variant ? guild_none : guild_have;
        case ConvIntent::Name: return name;
        case ConvIntent::Insult: return insult;
        case ConvIntent::Compliment: return compliment;
        case ConvIntent::Goodbye: return bye;
        case ConvIntent::Greeting: return greet_known;
        case ConvIntent::Directions: return variant ? dir_here : dir;
        default: break;
    }
    static Pools const empty;
    return empty;
}

} // namespace

LangData const& TraditionalChinese()
{
    static LangData const d = {
        &PoolsZhTW,
        { { "蛤？", "嗯？", "什麼？" },
          { "什麼意思？", "呃，不太懂你的意思", "可以再說一次嗎？", "蛤？你說什麼？" },
          { "抱歉，你是什麼意思？", "不太懂，可以換個說法嗎？", "嗯？可以說詳細一點嗎？" } },
        { { "又來？", "聽到了", "嗯嗯" },
          { "你剛剛說過了", "第一次就聽到了", "我還在，還有別的嗎？", "嗯，我在聽" },
          { "你剛剛說過了啦 :) 怎麼了？", "我還在！需要幫忙嗎？", "第一次就懂了，謝啦 :)" } },
        { { "……", "你想幹嘛", "別洗頻了" },
          { "嗯嗯，我在", "你一直講同一句，需要什麼？", "我不會走，問吧" },
          { "我就在這，需要什麼就說 :)", "聊吧，你想聊什麼？" } },
        { "魚人為什麼要過馬路？嗚啦啦啦",
          "換一顆燈泡要幾個聖騎士？零個，他們開無敵爐石回家了",
          "一個戰士走進酒館，嘲諷了所有人，然後被趕出去了",
          "我跟法師要喝的，結果他幫我堆了一座水山",
          "不會潛行的盜賊叫什麼？戰士",
          "我跟爐石有很多共同點，都一直在冷卻",
          "補師不會無聊死，只會被拉下一波怪的人害死",
          "地精為什麼喜歡打團？終於可以從下面仰望王了",
          "坦又全拉了哈哈哈" },
        { "你咧？", "你呢？", "你也是？", "你還好嗎？" },
        { { "warrior", "戰士" }, { "paladin", "聖騎士" }, { "hunter", "獵人" }, { "rogue", "盜賊" }, { "priest", "牧師" },
          { "death knight", "死亡騎士" }, { "shaman", "薩滿" }, { "mage", "法師" }, { "warlock", "術士" }, { "monk", "武僧" },
          { "druid", "德魯伊" }, { "demon hunter", "惡魔獵人" }, { "evoker", "喚能師" }, { "adventurer", "冒險者" },
          { "out questing", "解任務" }, { "running errands in town", "在城裡辦事" },
          { "just wandering around", "隨便晃晃" }, { "running with a group", "跟隊伍跑" }, { "just hanging around", "掛著休息" },
          { "alchemy", "鍊金術" }, { "blacksmithing", "鍛造" }, { "enchanting", "附魔" }, { "engineering", "工程學" },
          { "herbalism", "草藥學" }, { "leatherworking", "製皮" }, { "mining", "採礦" }, { "skinning", "剝皮" },
          { "tailoring", "裁縫" } },
        "和",
        "這附近",
        {
            { "Stormwind", { "暴風城", "暴風" }, "暴風城", "從艾爾文森林沿著路走，或在鐵爐堡搭礦道地鐵" },
            { "Ironforge", { "鐵爐堡", "鐵爐" }, "鐵爐堡", "在丹莫洛，或從暴風城搭礦道地鐵" },
            { "Darnassus", { "達納蘇斯" }, "達納蘇斯", "在泰達希爾上，從黑海岸的奧伯丁搭船到魯瑟蘭村" },
            { "Orgrimmar", { "奧格瑪" }, "奧格瑪", "在杜洛塔，從提里斯法林地搭飛艇直達" },
            { "Thunder Bluff", { "雷霆崖" }, "雷霆崖", "在莫高雷的高崖上，搭升降梯上去" },
            { "Undercity", { "幽暗城" }, "幽暗城", "入口在提里斯法林地，羅德隆廢墟旁邊" },
            { "Elwynn Forest", { "艾爾文森林", "艾爾文" }, "艾爾文森林", "暴風城周圍的森林，從正門出去" },
            { "Westfall", { "西部荒野" }, "西部荒野", "艾爾文森林的正西邊" },
            { "Duskwood", { "暮色森林" }, "暮色森林", "艾爾文森林的南邊" },
            { "Redridge Mountains", { "赤脊山" }, "赤脊山", "艾爾文森林的東邊" },
            { "Dun Morogh", { "丹莫洛" }, "丹莫洛", "鐵爐堡周圍的雪地" },
            { "Loch Modan", { "洛克莫丹" }, "洛克莫丹", "丹莫洛的東邊" },
            { "Teldrassil", { "泰達希爾" }, "泰達希爾", "從黑海岸的奧伯丁搭船去魯瑟蘭村" },
            { "Darkshore", { "黑海岸" }, "黑海岸", "泰達希爾南邊的海岸，從魯瑟蘭村搭船" },
            { "Durotar", { "杜洛塔" }, "杜洛塔", "獸人新手區，奧格瑪就在這，貧瘠之地的正東邊" },
            { "Mulgore", { "莫高雷" }, "莫高雷", "貧瘠之地的西南邊，雷霆崖在那裡" },
            { "The Barrens", { "貧瘠之地", "十字路口" }, "貧瘠之地", "在杜洛塔和莫高雷中間，中心是十字路口" },
            { "Tirisfal Glades", { "提里斯法林地", "提里斯法" }, "提里斯法林地", "不死族新手區，下面是幽暗城" },
            { "the Deadmines", { "死亡礦坑", "死礦" }, "死亡礦坑", "西部荒野月溪鎮下面，入口在礦坑裡" },
            { "Wailing Caverns", { "哀嚎洞穴", "哀嚎" }, "哀嚎洞穴", "貧瘠之地，十字路口西南邊綠洲旁的洞" },
            { "Ragefire Chasm", { "怒焰裂谷", "怒焰" }, "怒焰裂谷", "在奧格瑪裡面，暗影裂谷那邊" },
            { "Shadowfang Keep", { "影牙城堡", "影牙" }, "影牙城堡", "銀松森林裡的城堡" },
            { "Blackfathom Deeps", { "黑暗深淵" }, "黑暗深淵", "在梣谷的海岸邊" },
            { "Gnomeregan", { "諾姆瑞根" }, "諾姆瑞根", "丹莫洛，鐵爐堡的西邊" },
            { "Razorfen Kraul", { "剃刀沼澤" }, "剃刀沼澤", "貧瘠之地最南邊，千針石林附近" },
            { "the Scarlet Monastery", { "血色修道院", "血色" }, "血色修道院", "提里斯法林地的東北邊" },
            { "the Stockade", { "監獄", "暴風城監獄" }, "暴風城監獄", "在暴風城裡面" },
        },
        {
            /* you */        { "你", "妳", "您" },
            /* insult */     { "白癡", "笨蛋", "雷包", "滾", "閉嘴", "垃圾", "智障", "廢物", "很爛" },
            /* bot */        { "機器人", "外掛", "腳本", "真人" },
            /* bye */        { "掰掰", "再見", "回頭見", "下次見", "晚安", "先閃", "下線了" },
            /* thanks */     { "謝謝", "謝啦", "感謝", "感恩", "多謝", "3q" },
            /* joke */       { "笑話", "講個笑話", "梗", "逗我" },
            /* duel */       { "決鬥", "切磋", "單挑" },
            /* way */        { "怎麼去", "怎麼走", "在哪裡", "在哪", "路線", "去哪" },
            /* quest */      { "任務" },
            /* quest_plea */ { "幫我", "幫幫", "哪裡", "怎麼", "卡住", "找不到" },
            /* quest_join */ { "一起", "一塊" },
            /* guild */      { "公會" },
            /* trade */      { "專業", "製作", "做個", "配方", "圖紙", "採礦", "草藥", "剝皮", "裁縫", "鍊金", "鍛造",
                               "工程", "製皮", "附魔", "釣魚", "烹飪" },
            /* want_trade */ { "交易", "換", "買賣" },
            /* where_from */ { "哪裡人", "從哪來", "哪來的" },
            /* name */       { "叫什麼", "名字", "你是誰" },
            /* where_you */  { "你在哪", "在哪呢", "你在哪裡" },
            /* level */      { "等級", "幾等", "幾級" },
            /* cls */        { "職業", "專精", "天賦" },
            /* how */        { "怎麼樣", "好嗎", "還好嗎", "如何", "最近好" },
            /* doing */      { "在幹嘛", "幹嘛呢", "在做什麼", "忙嗎" },
            /* group */      { "組隊", "副本", "團隊", "邀請", "揪團", "隊伍", "組團" },
            /* group_ask */  { "來嗎", "去嗎", "一起", "要不要", "需要", "加入" },
            /* like */       { "好玩", "喜歡" },
            /* help */       { "幫忙", "幫我", "救命", "求救" },
            /* compliment */ { "厲害", "強", "大大", "讚", "漂亮" },
            /* greet */      { "你好", "嗨", "哈囉", "安安", "大家好" },
            /* question */   { "嗎", "什麼", "為什麼", "怎麼", "哪", "誰" },
        },
        true,   // Chinese writes no spaces between words
    };
    return d;
}

} // namespace Playerbot::V2::ConvData
