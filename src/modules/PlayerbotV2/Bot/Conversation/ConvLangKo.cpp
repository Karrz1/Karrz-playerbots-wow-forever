// The conversation in Korean (koKR): the friendly -요 register of Korean game chat with a little ㅋㅋ. No particle right after a
// placeholder whose form depends on the last letter of the word (은/는, 이/가, 을/를, 라고/이라고): {cls}, {zone}, {self} ... are
// followed by 에, 에서, 입니다 or nothing. Keywords match anywhere in the line (LangData::substring), since Korean endings follow
// the word without a space ("몇렙이야"); spacing varies, so "뭐해" and "뭐 해" are both listed.

#include "ConvLang.h"

namespace Playerbot::V2::ConvData {

namespace {

Pools const& PoolsKo(ConvIntent intent, int variant)
{
    static Pools const how = {
        { "그럭저럭", "좋아", "살아 있음", "그냥 그래" },
        { "잘 지내요, 님은요?", "좋아요", "괜찮아요, {doing}", "무난해요, {doing}", "나쁘지 않아요" },
        { "아주 좋아요, 물어봐 줘서 고마워요! 님은요?", "좋아요, {doing}. 님은 어때요?", "최고예요, 고마워요 :)" } };
    static Pools const from = {
        { "이 근처", "{zone}", "몰라, 지금 {zone}" },
        { "지금 {zone}", "이 근처예요, 지금은 {zone}", "여기저기 다녔어요, 지금은 {zone}" },
        { "그냥 이 동네 {cls}, 지금 {zone}에 있어요", "여기저기요, 지금은 {zone}, 님은요?", "여행 많이 해요, 지금 {zone}에 있어요 :)" } };
    static Pools const where = {
        { "{zone}", "지금 {zone}", "{zone}에 있음" },
        { "{zone}에 있어요", "지금 {zone}", "{zone} 쪽에 있어요", "지금 {zone}에 있음" },
        { "{zone} 쪽에 있어요 :)", "지금 {zone}, 찾으러 와요!", "{zone}에서 찾을 수 있어요" } };
    static Pools const level = {
        { "{lvl}", "{lvl} {cls}", "{lvl}렙" },
        { "{lvl}레벨 {cls}", "{lvl}렙 {cls}예요", "{lvl} {cls}, 님은요?", "{lvl}렙" },
        { "{lvl}레벨 {cls}입니다 :)", "{lvl}레벨 {cls}, 님은요?", "{lvl} {cls}, 아직 렙업 중" } };
    static Pools const cls = {
        { "{cls}", "{cls}, 왜요?", "직업: {cls}" },
        { "직업은 {cls}", "{cls}, {lvl}레벨", "{lvl} {cls}", "{cls} 키워요" },
        { "{cls}입니다 :) {lvl}레벨", "{cls}, 진짜 재밌어요!", "{cls}, 완전 좋아해요" } };
    static Pools const doing = {
        { "{doing}", "별거 안 함", "{doing}, 왜요?" },
        { "{doing}", "별거 없어요, {doing}", "{zone}에서 {doing}", "{doing}, 님은요?" },
        { "{zone}에서 {doing}, 님은요?", "{doing}, 재밌어요 :)", "{doing}, 님은 뭐 해요?" } };
    static Pools const group_free = {
        { "ㅇㅋ 초대", "좋아", "초대" },
        { "좋아요, 초대해 주세요", "물론! 초대 주세요", "좋네요, 초대해 주세요", "그래요 뭐, 초대" },
        { "좋아요, 초대 보내 주세요 :)", "재밌겠다, 초대하면 갈게요", "기꺼이요, 초대만 보내 주세요" } };
    static Pools const group_busy = {
        { "파티 중", "바쁨", "안 돼" },
        { "이미 파티 중이에요, 미안해요", "지금 파티랑 다녀요", "지금 파티 중" },
        { "이미 파티 중이에요, 미안해요! 나중에요 :)", "지금 파티랑 다니는 중이라 조금 있다 다시 물어봐 줄래요?" } };
    static Pools const group_too_high = {
        { "님한테 너무 낮음", "님 레벨 훨씬 높음", "아니요, 레벨 차이" },
        { "레벨이 저보다 좀 높으시네요, 미안해요", "제가 짐만 될 거예요, 레벨 차이가 커요", "미안해요, 레벨 차이가 너무 나요" },
        { "미안해요, 레벨이 훨씬 높으셔서 제가 발목 잡을 거예요 :)", "너무 앞서 계셔서 제가 느리게 할 거예요, 미안해요!" } };
    static Pools const group_not_now = {
        { "지금은 안 돼", "지금 못 해", "나중에" },
        { "지금은 안 돼요, 미안해요", "지금 뭐 하는 중이라 못 해요", "조금 있다가요, 지금은 안 돼요" },
        { "지금은 안 돼요 미안해요, 조금 나중에 어때요? :)", "지금 바로는 못 해요, 몇 분 뒤에 다시 물어봐 줄래요?" } };
    static Pools const quest_have = {
        { "{quest}", "{quest} 하는 중", "{quest} 진행 중" },
        { "저도 {quest} 하는 중이에요", "지금 {quest} 하는 중, 뭐 필요해요?", "{quest}, 님은요?" },
        { "저도 {quest} 하는 중이에요, 어디 있는지 알려주면 도와줄게요 :)", "지금 {quest} 하는 중이에요, 어디서 막혔는지 말해 줘요" } };
    static Pools const quest_none = {
        { "무슨 퀘", "어떤 거", "이름?" },
        { "무슨 퀘스트요?", "어떤 퀘스트예요?", "퀘스트 이름이 뭐예요?" },
        { "물론이죠, 무슨 퀘스트예요?", "기꺼이요, 퀘스트 이름이 뭐예요?", "어디서 막혔어요? 위치 알려줘요 :)" } };
    static Pools const trade_have = {
        { "{prof}", "{prof} 해요", "{prof}, 왜요?" },
        { "{prof} 있어요", "{prof} 해요, 뭐 필요해요?", "{prof} 해요, 뭐 찾아요?" },
        { "{prof} 있어요, 뭐 필요해요?", "{prof}, 할 수 있으면 도와줄게요 :)", "{prof}, 뭐 찾는지 말해 줘요!" } };
    static Pools const trade_none = {
        { "아니", "없음", "ㄴㄴ" },
        { "아직 전문기술 없어요", "별로요, 아직 렙업 중", "아직 없음" },
        { "아직 전문기술 없어요, 미안해요! 렙업 중이에요 :)", "아직 하나도 안 배웠어요, 나중에요!" } };
    static Pools const guild_have = {
        { "{guild}", "{guild} 소속", "<{guild}>" },
        { "{guild} 소속이에요", "{guild}, 님은요?", "<{guild}> 소속" },
        { "<{guild}> 소속이에요, 좋은 사람들 :)", "<{guild}>예요, 길드 찾아요?" } };
    static Pools const guild_none = {
        { "없음", "ㄴㄴ", "길드 없음" },
        { "길드 없어요", "지금은 무소속", "아직 길드 없음" },
        { "지금 길드 없어요, 길드원 모집해요? :)", "아직 길드 없어요, 좋은 길드 알아요?" } };
    static Pools const name = {
        { "{self}", "{self}", "이름: {self}" },
        { "{self}입니다", "{self}, 님은요?", "제 이름: {self}" },
        { "{self}입니다, 반가워요 :)", "{self}, 님은 누구세요?", "그냥 {self}입니다" } };
    static Pools const insult = {
        { "그래 뭐", "ok", "ㅇㅋ" },
        { "아 그래요", "너무하네", "알겠어요", "와 오케이" },
        { "그건 좀 아니에요", "그럴 필요까진 없잖아요", "알겠어요... 넘어갈게요 :)" } };
    static Pools const compliment = {
        { "ok", "ㄳ", "ㅇㅇ" },
        { "고마워요!", "ㄳㄳ", "고마워요, 님도요", "기분 좋네요" },
        { "아 고마워요 :)", "고마워요, 친절하시네요!", "고마워요, 님도 엄청 잘하세요 :)" } };
    static Pools const bye = {
        { "ㅂㅂ", "안녕", "바이" },
        { "잘 가요", "안녕!", "또 봐요", "나중에 봐요" },
        { "잘 가요, 조심히 :)", "또 봐요!", "좋은 저녁 보내요, 바이!" } };
    static Pools const greet_known = {
        { "ㅎㅇ", "하이", "{sender}님 하이" },
        { "{sender}님 안녕", "{sender}님 하이!", "어, 무슨 일이에요?", "안녕하세요 {sender}님" },
        { "{sender}님 안녕하세요! 반가워요 :)", "{sender}님, 언제든 준비됐어요", "안녕하세요 {sender}님, 뭐 도와드릴까요?" } };
    static Pools const dir_here = {
        { "여기예요", "이미 여기", "여기" },
        { "제가 지금 여기 있어요", "이미 가까워요, 저도 여기 있어요" },
        { "제가 지금 여기 있어요 :)", "거의 다 왔어요, 같은 지역에 있어요" } };
    static Pools const dir = {
        { "{route}", "{dest}: {route}" },
        { "{dest}? {route}", "{route}", "{dest}: {route}" },
        { "{dest}: {route}", "{dest}? {route} :)", "{dest}: {route}. 길 잃으면 M 눌러서 지도 봐요" } };
    static Pools const duel_yes = {
        { "ㅇㅋ", "ㅇㅋ 신청해", "덤벼" },
        { "좋아요, 신청하세요", "오케이, 해봐요", "좋아요, 결투 신청해요", "그래요, 왜 안 돼요" },
        { "좋아요, 신청하세요 :)", "기꺼이요, 결투 신청해요", "오케이, 행운을!" } };
    static Pools const duel_not_now = {
        { "ㄴㄴ", "지금은 안 돼", "바쁨" },
        { "지금은 안 돼요", "나중에요", "지금은 못 해요, 미안해요" },
        { "미안해요, 지금은 안 돼요, 나중에요 :)", "지금은 못 해요, 조금 있다 다시 물어봐 줄래요?" } };
    static Pools const duel_too_far = {
        { "ㄴㄴ 불공평", "ㅋㅋ 아니", "공정하지 않음" },
        { "레벨 차이가 너무 나요", "공정한 싸움이 아니에요, 미안해요", "하, 아니요, 레벨 차이가 커요" },
        { "미안해요, 레벨 차이가 커서 공정한 결투가 안 돼요", "공정하지 않을 거예요, 레벨 비슷해지면 해요 :)" } };
    static Pools const duel_not_here = {
        { "여기선 안 됨", "여기선 못 해" },
        { "여기선 결투 못 해요", "여기 안에서는 안 돼요, 미안해요" },
        { "미안해요, 여기서는 결투가 안 돼요 :)" } };
    static Pools const want_trade = {
        { "뭐", "뭘로", "뭐 있어요" },
        { "뭐 찾아요?", "상황 따라요, 뭐 필요해요?", "좋아요, 뭐 필요해요?", "생각한 거 있어요?" },
        { "물론이죠, 뭐 찾아요?", "기꺼이요, 뭐 필요해요?", "뭐 생각하고 있었어요? :)" } };
    static Pools const thanks = {
        { "ㄴㄴ", "ㅇㅇ", "ㅇㅋ" },
        { "별말씀을요", "괜찮아요", "언제든지요", "천만에요" },
        { "전혀 문제없어요 :)", "언제든지요!", "천만에요, 즐겜하세요" } };
    static Pools const not_a_bot = {
        { "ㅋㅋ 아니", "아닌데?", "봇처럼 보여?", "님이 봇" },
        { "ㅋㅋ 아니요, 그냥 게임 중", "아니요, 왜요?", "하하 아니요", "아니요, 타자가 느릴 뿐" },
        { "하하 아니요, 평범한 플레이어예요 :)", "아니요! 그냥 게임 즐기는 중", "아니요, 키보드 앞의 저예요 :)" } };
    static Pools const like_it = {
        { "괜찮아", "응", "물론" },
        { "네, 재밌어요", "좋아해요", "괜찮아요, 즐기는 중", "네, 많이 해요" },
        { "네, 엄청 재밌게 하고 있어요 :)", "좋아요, 옛날 생각나요", "진짜 재밌어요, 님은요?" } };
    static Pools const help = {
        { "뭘", "뭐", "왜" },
        { "뭘요?", "물론이죠, 뭐 필요해요?", "무슨 일이에요?", "글쎄요, 뭔데요?" },
        { "물론이죠, 뭐 필요해요? :)", "할 수 있으면 도와줄게요, 무슨 일이에요?", "뭘 도와드릴까요?" } };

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

LangData const& Korean()
{
    static LangData const d = {
        &PoolsKo,
        { { "뭐?", "엥?", "네?" },
          { "무슨 뜻이에요?", "음, 무슨 말인지 잘 모르겠어요", "다시 말해 줄래요?", "엥? 무슨 말이에요?" },
          { "미안해요, 무슨 뜻이에요?", "잘 이해가 안 돼요, 다르게 말해 줄래요?", "음? 좀 더 자세히 말해 줘요" } },
        { { "또?", "들었어", "네네" },
          { "그거 아까 말했어요", "처음에 들었어요", "아직 여기 있어요, 다른 건요?", "네, 듣고 있어요" },
          { "아까 말했잖아요 :) 무슨 일이에요?", "아직 여기 있어요! 뭐 도와줄까요?", "처음에 이해했어요, 고마워요 :)" } },
        { { "...", "뭐 원해", "도배 그만" },
          { "네네, 여기 있어요", "계속 같은 말 하시네요, 뭐 필요해요?", "안 가요, 물어봐요" },
          { "바로 여기 있어요, 필요한 거 말해 줘요 :)", "얘기해요, 무슨 얘기 하고 싶어요?" } },
        { "멀록이 길을 건넌 이유는? 므르르르",
          "전구 갈려면 성기사 몇 명 필요해? 0명, 무적 쓰고 귀환함",
          "전사가 여관에 들어갔다. 전부 도발했다. 쫓겨났다",
          "마법사한테 마실 거 달랬더니 물이 산더미가 됐다",
          "은신 없는 도적은? 그냥 전사",
          "나랑 귀환석은 공통점이 많아, 둘 다 늘 쿨타임",
          "힐러는 지루해서 안 죽어, 다음 무리 끄는 사람 때문에 죽지",
          "노움이 공격대를 좋아하는 이유는? 드디어 보스를 아래에서 올려다볼 수 있어서",
          "탱이 또 다 끌었다 ㅋㅋㅋ" },
        { "님은요?", "님은 어때요?", "님도요?", "님은 잘 지내요?" },
        { { "warrior", "전사" }, { "paladin", "성기사" }, { "hunter", "사냥꾼" }, { "rogue", "도적" }, { "priest", "사제" },
          { "death knight", "죽음의 기사" }, { "shaman", "주술사" }, { "mage", "마법사" }, { "warlock", "흑마법사" }, { "monk", "수도사" },
          { "druid", "드루이드" }, { "demon hunter", "악마사냥꾼" }, { "evoker", "기원사" }, { "adventurer", "모험가" },
          { "out questing", "퀘스트 하는 중" }, { "running errands in town", "마을에서 볼일 보는 중" },
          { "just wandering around", "그냥 돌아다니는 중" }, { "running with a group", "파티랑 다니는 중" }, { "just hanging around", "그냥 쉬는 중" },
          { "alchemy", "연금술" }, { "blacksmithing", "대장기술" }, { "enchanting", "마법부여" }, { "engineering", "기계공학" },
          { "herbalism", "약초채집" }, { "leatherworking", "가죽세공" }, { "mining", "채광" }, { "skinning", "무두질" },
          { "tailoring", "재봉술" } },
        "그리고",
        "이 근처",
        {
            { "Stormwind", { "스톰윈드", "스톰" }, "스톰윈드", "엘윈 숲에서 길 따라 가거나, 아이언포지에서 지하철 타요" },
            { "Ironforge", { "아이언포지", "아포" }, "아이언포지", "던 모로에 있어요, 아니면 스톰윈드에서 지하철 타요" },
            { "Darnassus", { "다르나서스" }, "다르나서스", "텔드랏실 위에 있어요, 어둠의 해안 아우버다인에서 배 타면 루테란 마을로 가요" },
            { "Orgrimmar", { "오그리마", "오그" }, "오그리마", "듀로타에 있어요, 티리스팔 숲에서 비행선 타면 바로 가요" },
            { "Thunder Bluff", { "썬더 블러프", "썬더블러프" }, "썬더 블러프", "멀고어 고원 위에 있어요, 승강기 타요" },
            { "Undercity", { "언더시티" }, "언더시티", "입구는 티리스팔 숲, 로데론 폐허 옆이에요" },
            { "Elwynn Forest", { "엘윈 숲", "엘윈" }, "엘윈 숲", "스톰윈드 둘레 숲이에요, 정문으로 나가요" },
            { "Westfall", { "서부 몰락지대", "몰락지대" }, "서부 몰락지대", "엘윈 숲 바로 서쪽이에요" },
            { "Duskwood", { "그늘숲" }, "그늘숲", "엘윈 숲 남쪽이에요" },
            { "Redridge Mountains", { "붉은마루 산맥", "붉은마루" }, "붉은마루 산맥", "엘윈 숲 동쪽이에요" },
            { "Dun Morogh", { "던 모로", "던모로" }, "던 모로", "아이언포지 둘레 눈 덮인 지역이에요" },
            { "Loch Modan", { "모단 호수" }, "모단 호수", "던 모로 동쪽이에요" },
            { "Teldrassil", { "텔드랏실" }, "텔드랏실", "어둠의 해안 아우버다인에서 루테란 마을행 배 타요" },
            { "Darkshore", { "어둠의 해안" }, "어둠의 해안", "텔드랏실 남쪽 해안이에요, 루테란 마을에서 배 타요" },
            { "Durotar", { "듀로타" }, "듀로타", "오크 시작 지역이에요, 오그리마가 있고 불모의 땅 바로 동쪽" },
            { "Mulgore", { "멀고어" }, "멀고어", "불모의 땅 남서쪽이에요, 썬더 블러프가 있어요" },
            { "The Barrens", { "불모의 땅", "크로스로드" }, "불모의 땅", "듀로타와 멀고어 사이예요, 중심 마을은 크로스로드" },
            { "Tirisfal Glades", { "티리스팔 숲", "티리스팔" }, "티리스팔 숲", "언데드 시작 지역이에요, 아래에 언더시티" },
            { "the Deadmines", { "죽음의 폐광", "폐광" }, "죽음의 폐광", "서부 몰락지대 달그늘 마을 아래, 광산 안에 입구가 있어요" },
            { "Wailing Caverns", { "통곡의 동굴" }, "통곡의 동굴", "불모의 땅, 크로스로드 남서쪽 오아시스 옆 동굴이에요" },
            { "Ragefire Chasm", { "성난불길 협곡" }, "성난불길 협곡", "오그리마 안, 어둠의 틈에 있어요" },
            { "Shadowfang Keep", { "그림자송곳니 성채", "그송" }, "그림자송곳니 성채", "은빛소나무 숲에 있는 성이에요" },
            { "Blackfathom Deeps", { "검은심연의 나락", "검심" }, "검은심연의 나락", "잿빛 골짜기 해안에 있어요" },
            { "Gnomeregan", { "놈리건" }, "놈리건", "던 모로, 아이언포지 서쪽이에요" },
            { "Razorfen Kraul", { "가시덩굴 우리" }, "가시덩굴 우리", "불모의 땅 남쪽 끝, 버섯구름 봉우리 근처예요" },
            { "the Scarlet Monastery", { "붉은십자군 수도원", "수도원" }, "붉은십자군 수도원", "티리스팔 숲 북동쪽이에요" },
            { "the Stockade", { "스톰윈드 지하감옥", "지하감옥" }, "스톰윈드 지하감옥", "스톰윈드 안에 있어요" },
        },
        {
            /* you */        { "님", "당신", "너는", "너도", "넌", "니가" },   // not a bare "너": it is in "너무" (too much)
            /* insult */     { "바보", "멍청이", "트롤러", "꺼져", "닥쳐", "쓰레기", "못하네", "발컨" },
            /* bot */        { "봇", "봇이야", "봇이에요", "인공지능", "사람이야", "사람이에요", "프로그램" },
            /* bye */        { "ㅂㅂ", "바이", "잘가", "잘 가", "잘가요", "안녕히", "나중에 봐", "또 봐", "굿밤", "잘자" },
            /* thanks */     { "고마워", "고마워요", "감사", "감사합니다", "ㄳ", "ㄱㅅ", "땡큐" },
            /* joke */       { "농담", "웃긴 얘기", "개그", "웃겨 봐" },
            /* duel */       { "결투", "결투해", "결투할래", "듀얼" },
            /* way */        { "어떻게 가", "어떻게 가요", "가는 길", "어디 있어", "어디예요", "어딨어", "가는 법" },
            /* quest */      { "퀘스트", "퀘", "퀘스트요" },
            /* quest_plea */ { "도와줘", "도와주세요", "어디", "어떻게", "막혔어", "못 찾겠어" },
            /* quest_join */ { "같이", "같이 할래", "같이해요" },
            /* guild */      { "길드", "길드요" },
            /* trade */      { "전문기술", "제작", "만들어", "레시피", "채광", "약초채집", "무두질", "재봉술", "연금술", "대장기술",
                               "기계공학", "가죽세공", "마법부여", "낚시", "요리" },
            /* want_trade */ { "거래", "거래할래", "교환" },
            /* where_from */ { "어디 출신", "어디서 왔어", "어디 사람" },
            /* name */       { "이름이 뭐야", "이름이 뭐예요", "이름 뭐야", "누구야", "누구세요" },
            /* where_you */  { "어디야", "어디예요", "어디 있어요", "님 어디" },
            /* level */      { "레벨", "렙", "몇렙", "몇 렙", "몇레벨" },
            /* cls */        { "직업", "무슨 직업", "전문화" },
            /* how */        { "잘 지내", "잘 지내요", "어때", "어떻게 지내", "괜찮아", "기분 어때" },
            /* doing */      { "뭐해", "뭐 해", "뭐하세요", "뭐 하세요", "뭐하고 있어", "바빠" },
            /* group */      { "파티", "던전", "공격대", "초대", "인던" },
            /* group_ask */  { "할래", "갈래", "같이", "가요", "필요해", "들어와" },
            /* like */       { "재밌어", "재밌어요", "좋아해", "좋아해요" },
            /* help */       { "도와줘", "도와주세요", "도움", "살려줘" },
            /* compliment */ { "최고", "잘한다", "멋져", "대박", "짱" },
            /* greet */      { "안녕", "안녕하세요", "하이", "ㅎㅇ", "반가워", "반가워요" },
            /* question */   { "왜", "어떻게", "어디", "누구", "언제", "뭐", "무슨" },
        },
        true,   // Korean endings follow the word without a space
    };
    return d;
}

} // namespace Playerbot::V2::ConvData
