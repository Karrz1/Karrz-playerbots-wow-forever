// Korean bot surnames (koKR): the client shows "Name Surname", so these are epithets a Korean player would add, written in
// Hangul without blanks: game slang and memes (만렙장인, 존버), food (치킨러버, 떡볶이), office life (월급루팡) and a few heroic
// ones. Not consumed: bots may share a surname.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& KoreanSurnames()
{
    static std::vector<Name> const names = {
        // ---- game slang and memes ------------------------------------------------------------------------------------------
        { "만렙장인", kAny }, { "존버", kAny }, { "갓겜러", kAny }, { "쌀먹", kAny }, { "현질왕", kAny },
        { "무과금", kAny }, { "뉴비", kAny }, { "고인물", kAny }, { "트롤러", kAny }, { "캐리장인", kAny },
        { "버스기사", kAny }, { "탱커장인", kAny }, { "힐러천사", kAny }, { "딜러지존", kAny }, { "막타장인", kAny },
        { "광클러", kAny }, { "잠수부", kAny }, { "렉걸림", kAny }, { "전멸요정", kAny }, { "부활요정", kAny },
        { "득템요정", kAny }, { "꽝손", kAny }, { "금손", kAny }, { "똥손", kAny }, { "풀링장인", kAny },
        // ---- food ---------------------------------------------------------------------------------------------------------
        { "치킨러버", kAny }, { "김치왕", kAny }, { "떡볶이", kAny }, { "라면마스터", kAny }, { "삼겹살", kAny },
        { "소주한잔", kAny }, { "치맥", kAny }, { "김밥천국", kAny }, { "붕어빵", kAny }, { "호떡", kAny },
        { "짜장면", kAny }, { "짬뽕", kAny }, { "비빔밥", kAny }, { "순대", kAny }, { "만두", kAny },
        // ---- everyday and office ------------------------------------------------------------------------------------------
        { "월급루팡", kAny }, { "야근전사", kAny }, { "칼퇴요정", kAny }, { "출근거부", kAny }, { "집순이", kFemale },
        { "집돌이", kMale }, { "아재개그", kAny }, { "잠꾸러기", kAny }, { "먹보", kAny }, { "덜렁이", kAny },
        { "투덜이", kAny }, { "허당", kAny }, { "귀요미", kAny }, { "멋쟁이", kAny }, { "새벽감성", kAny },
        // ---- folk and heroic ----------------------------------------------------------------------------------------------
        { "도깨비", kAny }, { "구미호", kAny }, { "해태", kAny }, { "청룡", kAny }, { "백호", kAny },
        { "주작", kAny }, { "현무", kAny }, { "강철심장", kAny }, { "폭풍검", kAny }, { "달빛검", kAny },
        { "불꽃주먹", kAny }, { "얼음칼날", kAny }, { "그림자", kAny }, { "천둥", kAny }, { "바람개비", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
