// The conversation in Simplified Chinese (zhCN): mainland game-chat Chinese, casual, with the usual 哈哈 and 3q. Chinese has no
// spaces between words, so keywords match anywhere in the line (LangData::substring). Place and class names are the official
// zhCN client names. No Latin-letter or digit keywords (other than "3q"): with substring matching they would fire inside
// English words ("hi" in "this").

#include "ConvLang.h"

namespace Playerbot::V2::ConvData {

namespace {

Pools const& PoolsZhCN(ConvIntent intent, int variant)
{
    static Pools const how = {
        { "还行", "挺好", "活着", "凑合" },
        { "挺好的，你呢？", "不错", "还行，{doing}", "一般般，{doing}", "还不错" },
        { "特别好，谢谢关心！你呢？", "挺好的，{doing}。你怎么样？", "超好，谢啦 :)" } };
    static Pools const from = {
        { "附近", "{zone}", "说不清，现在在{zone}" },
        { "现在在{zone}", "就这附近，现在在{zone}", "到处跑，现在在{zone}" },
        { "本地{cls}一个，现在在{zone}", "到处跑，现在在{zone}，你呢？", "经常旅行，现在在{zone} :)" } };
    static Pools const where = {
        { "{zone}", "在{zone}", "{zone}这边" },
        { "我在{zone}", "现在在{zone}", "在{zone}那边", "目前在{zone}" },
        { "我在{zone}那边 :)", "现在在{zone}，来找我！", "你可以在{zone}找到我" } };
    static Pools const level = {
        { "{lvl}", "{lvl} {cls}", "{lvl}级" },
        { "{lvl}级{cls}", "我{lvl}级{cls}", "{lvl}级{cls}，你呢？", "{lvl}级" },
        { "{lvl}级{cls} :)", "{lvl}级{cls}，你呢？", "{lvl}级{cls}，还在练级" } };
    static Pools const cls = {
        { "{cls}", "{cls}，怎么了？", "职业：{cls}" },
        { "我玩{cls}", "{cls}，{lvl}级", "{lvl}级{cls}", "在练{cls}" },
        { "{cls} :) {lvl}级", "{cls}，超好玩！", "{cls}，爱死了" } };
    static Pools const doing = {
        { "{doing}", "没干啥", "{doing}，咋了？" },
        { "{doing}", "没啥，{doing}", "在{zone}{doing}", "{doing}，你呢？" },
        { "在{zone}{doing}，你呢？", "{doing}，挺好玩 :)", "{doing}，你在干嘛？" } };
    static Pools const group_free = {
        { "行，邀请", "好", "组" },
        { "好啊，邀请我", "当然！发邀请", "不错，邀请我吧", "行吧，邀请" },
        { "好啊，给我发邀请 :)", "听起来不错，邀请我就来", "乐意，发个邀请就行" } };
    static Pools const group_busy = {
        { "有队了", "在忙", "不行" },
        { "我已经有队了，抱歉", "在跟队伍跑", "现在在队里" },
        { "我已经有队了，抱歉！下次吧 :)", "我在跟队伍跑，过会儿再问我？" } };
    static Pools const group_too_high = {
        { "我太低了", "你等级高太多", "不了，等级差太多" },
        { "你等级比我高不少，抱歉", "我只会拖后腿，等级差太多", "抱歉，等级差太大了" },
        { "抱歉，你等级高太多了，我会拖累你的 :)", "你领先太多了，我会拖慢你，抱歉！" } };
    static Pools const group_not_now = {
        { "现在不行", "没空", "等会儿" },
        { "现在不行，抱歉", "在忙别的，去不了", "等一下，现在不行" },
        { "现在不行，抱歉，晚点怎么样？:)", "现在去不了，过几分钟再问我？" } };
    static Pools const quest_have = {
        { "{quest}", "在做{quest}", "{quest}进行中" },
        { "我也在做{quest}", "在做{quest}，需要啥？", "{quest}，你呢？" },
        { "我也在做{quest}，告诉我在哪我帮你 :)", "在做{quest}，说说你卡在哪了" } };
    static Pools const quest_none = {
        { "啥任务", "哪个", "叫啥？" },
        { "什么任务？", "哪个任务？", "任务叫什么？" },
        { "当然，什么任务？", "乐意，任务叫什么？", "卡在哪了？告诉我位置 :)" } };
    static Pools const trade_have = {
        { "{prof}", "我会{prof}", "{prof}，咋了？" },
        { "我有{prof}", "我会{prof}，需要啥？", "我做{prof}，你找啥？" },
        { "我有{prof}，需要什么？", "{prof}，能帮就帮 :)", "{prof}，说说你要什么！" } };
    static Pools const trade_none = {
        { "没", "没有", "无" },
        { "还没有专业", "没啥，还在练级", "暂时没有" },
        { "还没有专业，抱歉！在练级呢 :)", "一个都还没学，以后吧！" } };
    static Pools const guild_have = {
        { "{guild}", "在{guild}", "<{guild}>" },
        { "我在{guild}", "{guild}，你呢？", "<{guild}>的" },
        { "我在<{guild}>，都是好人 :)", "<{guild}>，你在找公会吗？" } };
    static Pools const guild_none = {
        { "没", "没有", "无公会" },
        { "没公会", "现在没公会", "还没有公会" },
        { "现在没公会，你们招人吗？:)", "还没有公会，你知道好的吗？" } };
    static Pools const name = {
        { "{self}", "{self}", "名字：{self}" },
        { "我叫{self}", "{self}，你呢？", "我的名字：{self}" },
        { "我叫{self}，幸会 :)", "{self}，你是？", "叫我{self}就行" } };
    static Pools const insult = {
        { "随你", "ok", "行吧" },
        { "哦好吧", "过分了", "知道了", "哇行吧" },
        { "这就不太好了", "没必要吧", "好吧……算了 :)" } };
    static Pools const compliment = {
        { "ok", "3q", "嗯" },
        { "谢谢！", "谢啦", "谢谢，你也是", "真开心" },
        { "哎呀谢谢 :)", "谢谢，你人真好！", "谢谢，你也很厉害 :)" } };
    static Pools const bye = {
        { "88", "拜", "拜拜" },
        { "再见", "拜拜！", "回头见", "下次见" },
        { "再见，保重 :)", "下次见！", "晚上愉快，拜拜！" } };
    static Pools const greet_known = {
        { "嗨", "哟", "嗨{sender}" },
        { "你好{sender}", "嗨{sender}！", "哟，怎么了？", "{sender}你好" },
        { "{sender}你好！见到你真好 :)", "{sender}，随时准备好", "你好{sender}，需要帮忙吗？" } };
    static Pools const dir_here = {
        { "就在这", "已经到了", "这里" },
        { "我就在这里", "已经很近了，我也在这" },
        { "我就在这里 :)", "快到了，我们在同一个区域" } };
    static Pools const dir = {
        { "{route}", "{dest}：{route}" },
        { "{dest}？{route}", "{route}", "{dest}：{route}" },
        { "{dest}：{route}", "{dest}？{route} :)", "{dest}：{route}。迷路了按M看地图" } };
    static Pools const duel_yes = {
        { "行", "来吧", "来" },
        { "好，发吧", "行，来", "好啊，发决斗", "行啊，为啥不" },
        { "好，发吧 :)", "乐意，发决斗", "行，祝你好运！" } };
    static Pools const duel_not_now = {
        { "不", "现在不行", "在忙" },
        { "现在不行", "等会儿吧", "现在打不了，抱歉" },
        { "抱歉，现在不行，等会儿吧 :)", "现在打不了，过会儿再问我？" } };
    static Pools const duel_too_far = {
        { "不公平", "哈哈不了", "不公平啊" },
        { "等级差太多了", "这不公平，抱歉", "哈，不了，等级差太大" },
        { "抱歉，等级差太大，打不公平", "不公平的，等级接近了再打 :)" } };
    static Pools const duel_not_here = {
        { "这里不行", "这里打不了" },
        { "这里不能决斗", "在这里面不行，抱歉" },
        { "抱歉，这里不能决斗 :)" } };
    static Pools const want_trade = {
        { "啥", "换啥", "有啥" },
        { "你找什么？", "看情况，需要啥？", "好，需要什么？", "你想要啥？" },
        { "当然，你找什么？", "乐意，需要什么？", "你想换什么？:)" } };
    static Pools const thanks = {
        { "没事", "嗯", "ok" },
        { "不客气", "没事", "随时", "小意思" },
        { "完全没问题 :)", "随时！", "不客气，玩得开心" } };
    static Pools const not_a_bot = {
        { "哈哈不是", "不是啊？", "我像机器人吗？", "你才是机器人" },
        { "哈哈不是，就在玩游戏", "不是，咋了？", "哈哈不是", "不是，就是打字慢" },
        { "哈哈不是，普通玩家 :)", "不是！就是在享受游戏", "不是，键盘前面是我本人 :)" } };
    static Pools const like_it = {
        { "还行", "嗯", "当然" },
        { "嗯，挺好玩", "喜欢", "还行，玩得开心", "嗯，玩很多" },
        { "嗯，玩得超开心 :)", "喜欢，有种怀旧的感觉", "真的好玩，你呢？" } };
    static Pools const help = {
        { "啥", "咋", "嗯？" },
        { "什么事？", "当然，需要啥？", "怎么了？", "嗯，什么事？" },
        { "当然，需要什么？:)", "能帮就帮，怎么了？", "我能帮你什么？" } };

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

LangData const& SimplifiedChinese()
{
    static LangData const d = {
        &PoolsZhCN,
        { { "啥？", "嗯？", "什么？" },
          { "什么意思？", "呃，没太懂你的意思", "能再说一遍吗？", "嗯？你说啥？" },
          { "抱歉，你是什么意思？", "没太明白，能换个说法吗？", "嗯？能说详细点吗？" } },
        { { "又来？", "听到了", "嗯嗯" },
          { "你刚才说过了", "第一次就听到了", "我还在，还有别的吗？", "嗯，我在听" },
          { "你刚才说过啦 :) 怎么了？", "我还在！需要帮忙吗？", "第一次就懂了，谢谢 :)" } },
        { { "……", "你想干嘛", "别刷屏了" },
          { "嗯嗯，我在", "你一直说同一句，需要啥？", "我不走，问吧" },
          { "我就在这，需要什么就说 :)", "聊吧，你想聊什么？" } },
        { "鱼人为什么过马路？呜啦啦啦",
          "换个灯泡要几个圣骑士？零个，他们开无敌回城了",
          "一个战士走进酒馆，嘲讽了所有人，然后被赶出去了",
          "我找法师要喝的，结果他给我堆了一座水山",
          "不会潜行的潜行者叫什么？战士",
          "我和炉石有很多共同点，都老在冷却",
          "治疗不会无聊死，只会被拉下一波怪的人害死",
          "侏儒为什么喜欢打团？终于能从下面仰视boss了",
          "坦克又全拉了哈哈哈" },
        { "你呢？", "你怎么样？", "你也是？", "你还好吗？" },
        { { "warrior", "战士" }, { "paladin", "圣骑士" }, { "hunter", "猎人" }, { "rogue", "潜行者" }, { "priest", "牧师" },
          { "death knight", "死亡骑士" }, { "shaman", "萨满祭司" }, { "mage", "法师" }, { "warlock", "术士" }, { "monk", "武僧" },
          { "druid", "德鲁伊" }, { "demon hunter", "恶魔猎手" }, { "evoker", "唤魔师" }, { "adventurer", "冒险者" },
          { "out questing", "做任务" }, { "running errands in town", "在城里办事" },
          { "just wandering around", "随便逛逛" }, { "running with a group", "跟队伍跑" }, { "just hanging around", "挂机休息" },
          { "alchemy", "炼金术" }, { "blacksmithing", "锻造" }, { "enchanting", "附魔" }, { "engineering", "工程学" },
          { "herbalism", "草药学" }, { "leatherworking", "制皮" }, { "mining", "采矿" }, { "skinning", "剥皮" },
          { "tailoring", "裁缝" } },
        "和",
        "附近",
        {
            { "Stormwind", { "暴风城", "暴风" }, "暴风城", "从艾尔文森林沿着路走，或者在铁炉堡坐矿道地铁" },
            { "Ironforge", { "铁炉堡", "铁炉" }, "铁炉堡", "在丹莫罗，或者从暴风城坐矿道地铁" },
            { "Darnassus", { "达纳苏斯" }, "达纳苏斯", "在泰达希尔上，从黑海岸的奥伯丁坐船到鲁瑟兰村" },
            { "Orgrimmar", { "奥格瑞玛", "奥格" }, "奥格瑞玛", "在杜隆塔尔，从提瑞斯法林地坐飞艇直达" },
            { "Thunder Bluff", { "雷霆崖" }, "雷霆崖", "在莫高雷的高崖上，坐升降梯上去" },
            { "Undercity", { "幽暗城" }, "幽暗城", "入口在提瑞斯法林地，洛丹伦废墟旁边" },
            { "Elwynn Forest", { "艾尔文森林", "艾尔文" }, "艾尔文森林", "暴风城周围的森林，从正门出去" },
            { "Westfall", { "西部荒野" }, "西部荒野", "艾尔文森林正西边" },
            { "Duskwood", { "暮色森林" }, "暮色森林", "艾尔文森林南边" },
            { "Redridge Mountains", { "赤脊山" }, "赤脊山", "艾尔文森林东边" },
            { "Dun Morogh", { "丹莫罗" }, "丹莫罗", "铁炉堡周围的雪地" },
            { "Loch Modan", { "洛克莫丹" }, "洛克莫丹", "丹莫罗东边" },
            { "Teldrassil", { "泰达希尔" }, "泰达希尔", "从黑海岸的奥伯丁坐船去鲁瑟兰村" },
            { "Darkshore", { "黑海岸" }, "黑海岸", "泰达希尔南边的海岸，从鲁瑟兰村坐船" },
            { "Durotar", { "杜隆塔尔" }, "杜隆塔尔", "兽人新手区，奥格瑞玛就在这，贫瘠之地正东" },
            { "Mulgore", { "莫高雷" }, "莫高雷", "贫瘠之地西南边，雷霆崖在那里" },
            { "The Barrens", { "贫瘠之地", "十字路口" }, "贫瘠之地", "在杜隆塔尔和莫高雷之间，中心是十字路口" },
            { "Tirisfal Glades", { "提瑞斯法林地", "提瑞斯法" }, "提瑞斯法林地", "亡灵新手区，下面是幽暗城" },
            { "the Deadmines", { "死亡矿井", "死矿" }, "死亡矿井", "西部荒野月溪镇下面，入口在矿洞里" },
            { "Wailing Caverns", { "哀嚎洞穴", "哀嚎" }, "哀嚎洞穴", "贫瘠之地，十字路口西南的绿洲旁边的洞" },
            { "Ragefire Chasm", { "怒焰裂谷", "怒焰" }, "怒焰裂谷", "在奥格瑞玛里面，暗影裂口" },
            { "Shadowfang Keep", { "影牙城堡", "影牙" }, "影牙城堡", "银松森林里的城堡" },
            { "Blackfathom Deeps", { "黑暗深渊" }, "黑暗深渊", "在灰谷的海岸边" },
            { "Gnomeregan", { "诺莫瑞根", "矮子房" }, "诺莫瑞根", "丹莫罗，铁炉堡西边" },
            { "Razorfen Kraul", { "剃刀沼泽" }, "剃刀沼泽", "贫瘠之地最南边，千针石林附近" },
            { "the Scarlet Monastery", { "血色修道院", "血色" }, "血色修道院", "提瑞斯法林地东北边" },
            { "the Stockade", { "暴风城监狱", "监狱" }, "暴风城监狱", "在暴风城里面" },
        },
        {
            /* you */        { "你", "您" },
            /* insult */     { "傻", "笨蛋", "菜鸡", "滚", "闭嘴", "垃圾", "白痴", "废物" },
            /* bot */        { "机器人", "脚本", "人机", "真人", "ai吗", "外挂" },
            /* bye */        { "拜拜", "再见", "回头见", "下次见", "晚安", "先走了", "下线了" },
            /* thanks */     { "谢谢", "谢了", "谢啦", "感谢", "多谢", "3q" },
            /* joke */       { "笑话", "讲个笑话", "段子", "逗我" },
            /* duel */       { "决斗", "切磋" },
            /* way */        { "怎么去", "怎么走", "在哪里", "在哪儿", "在哪", "路线", "去哪" },
            /* quest */      { "任务" },
            /* quest_plea */ { "帮我", "帮帮", "哪里", "怎么", "卡住", "找不到" },
            /* quest_join */ { "一起", "一块" },
            /* guild */      { "公会" },
            /* trade */      { "专业", "制作", "做个", "配方", "图纸", "采矿", "草药", "剥皮", "裁缝", "炼金", "锻造",
                               "工程", "制皮", "附魔", "钓鱼", "烹饪" },
            /* want_trade */ { "交易", "换", "买卖" },
            /* where_from */ { "哪里人", "从哪来", "哪儿人" },
            /* name */       { "叫什么", "名字", "你是谁", "叫啥" },
            /* where_you */  { "你在哪", "在哪呢", "你在哪里" },
            /* level */      { "等级", "几级", "多少级" },
            /* cls */        { "职业", "专精", "天赋" },
            /* how */        { "怎么样", "好吗", "还好吗", "咋样", "最近如何" },
            /* doing */      { "在干嘛", "干嘛呢", "在做什么", "忙吗", "干啥" },
            /* group */      { "组队", "副本", "团队", "邀请", "组吗", "队伍" },
            /* group_ask */  { "来吗", "去吗", "一起", "要不要", "需要", "加入" },
            /* like */       { "好玩", "喜欢" },
            /* help */       { "帮忙", "帮我", "救命", "求助" },
            /* compliment */ { "厉害", "牛", "大佬", "强", "漂亮" },
            /* greet */      { "你好", "嗨", "哈喽", "大家好" },
            /* question */   { "吗", "什么", "为什么", "怎么", "哪", "谁", "啥" },
        },
        true,   // Chinese writes no spaces between words
    };
    return d;
}

} // namespace Playerbot::V2::ConvData
