/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "ChatTextBuilder.h"
#include "CreatureTextMgr.h"
#include "DB2Stores.h"
#include "LanguageMgr.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "WorldSession.h"
#include <cstdarg>

namespace
{
bool IsCreatureChat(ChatMsg chatType)
{
    switch (chatType)
    {
        case CHAT_MSG_MONSTER_SAY:
        case CHAT_MSG_MONSTER_PARTY:
        case CHAT_MSG_MONSTER_YELL:
        case CHAT_MSG_MONSTER_WHISPER:
        case CHAT_MSG_MONSTER_EMOTE:
        case CHAT_MSG_RAID_BOSS_EMOTE:
        case CHAT_MSG_RAID_BOSS_WHISPER:
            return true;
        default:
            return false;
    }
}

// The live realm sends a creature's line aimed at a player already finished: $n is the player's name, $c the class, $r the race,
// and $gmale:female; the word for the player's gender, all in the listener's language (captures of 11-22, 43 lines, EN and RU).
// The client only fills these in for the chat window, so a speech bubble showed "$n". %s (the speaker) stays for the client.
std::string FillInPlayerTokens(std::string const& text, Player const* target, LocaleConstant locale)
{
    if (text.find('$') == std::string::npos)
        return text;

    bool const female = target->GetNativeGender() == GENDER_FEMALE;
    auto genderName = [female](LocalizedString const& name, LocalizedString const& nameFemale, LocaleConstant loc) -> std::string
    {
        if (female && nameFemale[loc][0] != '\0')
            return nameFemale[loc];
        return name[loc];
    };

    std::string out;
    out.reserve(text.size() + 16);
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '$' || i + 1 >= text.size())
        {
            out += text[i];
            continue;
        }

        switch (text[i + 1])
        {
            case 'n': case 'N':
                out += target->GetName();
                ++i;
                break;
            case 'c': case 'C':
                if (ChrClassesEntry const* classEntry = sChrClassesStore.LookupEntry(target->GetClass()))
                    out += genderName(classEntry->Name, classEntry->NameFemale, locale);
                ++i;
                break;
            case 'r': case 'R':
                if (ChrRacesEntry const* raceEntry = sChrRacesStore.LookupEntry(target->GetRace()))
                    out += genderName(raceEntry->Name, raceEntry->NameFemale, locale);
                ++i;
                break;
            case 'g': case 'G':
            {
                // $gmale:female; - without the ':' and ';' it is not a gender pick, keep it as it is
                std::size_t const colon = text.find(':', i + 2);
                std::size_t const end = colon == std::string::npos ? std::string::npos : text.find(';', colon + 1);
                if (end == std::string::npos)
                {
                    out += text[i];
                    break;
                }
                out.append(female ? text.substr(colon + 1, end - colon - 1) : text.substr(i + 2, colon - i - 2));
                i = end;
                break;
            }
            default:
                out += text[i];
                break;
        }
    }
    return out;
}
}

namespace Trinity
{
ChatPacketSender::ChatPacketSender(ChatMsg chatType, ::Language language, WorldObject const* sender, WorldObject const* receiver,
    std::string message, uint32 achievementId /*= 0*/, LocaleConstant locale /*= LOCALE_enUS*/, uint32 broadcastTextId /*= 0*/, uint16 emoteId /*= 0*/, uint32 soundKitId /*= 0*/, SoundKitPlayType soundKitPlayType /*= SoundKitPlayType::Normal*/, uint32 playerConditionId /*= 0*/)
    : Type(chatType), Language(language), Sender(sender), Receiver(receiver), Text(std::move(message)), AchievementId(achievementId), Locale(locale), PlayerConditionID(playerConditionId)
{
    if (IsCreatureChat(Type) && sender && !sender->IsPlayer())
        if (Player const* target = Object::ToPlayer(receiver))
            Text = FillInPlayerTokens(Text, target, Locale);

    UntranslatedPacket.Initialize(Type, Language, Sender, Receiver, Text, AchievementId, "", Locale);
    UntranslatedPacket.Write();

    if (sender && sender->IsUnit() && emoteId)
    {
        EmotePacket.emplace();
        EmotePacket->Guid = sender->GetGUID();
        EmotePacket->EmoteID = emoteId;
        EmotePacket->Write();
    }

    SoundPacket = nullptr;
    if (soundKitId)
    {
        if (soundKitPlayType == SoundKitPlayType::Normal)
        {
            SoundPacket = std::make_unique<WorldPackets::Misc::PlaySound>(
                sender ? sender->GetGUID() : ObjectGuid::Empty,
                soundKitId,
                broadcastTextId
            );
        }
        else if (soundKitPlayType == SoundKitPlayType::ObjectSound)
        {
            SoundPacket = std::make_unique<WorldPackets::Misc::PlayObjectSound>(
                receiver ? receiver->GetGUID() : ObjectGuid::Empty,
                sender ? sender->GetGUID() : ObjectGuid::Empty,
                soundKitId,
                receiver ? receiver->GetPosition() : Position(),
                broadcastTextId
            );
        }
        SoundPacket->Write();
    }
}

void ChatPacketSender::operator()(Player const* player) const
{
    if (!player->MeetPlayerCondition(PlayerConditionID))
        return;

    if (SoundPacket)
        player->SendDirectMessage(SoundPacket->GetRawPacket());

    if (EmotePacket)
        player->SendDirectMessage(EmotePacket->GetRawPacket());

    // A creature line with no player target (a broadcast, or the creature itself as target) still has its $n/$c/$r/$g:
    // the client fills those from the packet's target, so a self-target line read the speaker's own name and race.
    // Fill them for each listener instead. A line aimed at a player was filled once from that player in the constructor,
    // and everyone nearby sees that player's name, as on live.
    if (IsCreatureChat(Type) && Sender && !Sender->IsPlayer() && !Object::ToPlayer(Receiver) && Text.find('$') != std::string::npos)
    {
        std::string text = FillInPlayerTokens(Text, player, Locale);
        if (!(Language == LANG_UNIVERSAL || Language == LANG_ADDON || Language == LANG_ADDON_LOGGED || player->CanUnderstandLanguage(Language)))
        {
            LocaleConstant const loc = player->GetSession() ? player->GetSession()->GetSessionDbcLocale() : DEFAULT_LOCALE;
            text = sLanguageMgr->Translate(text, Language, loc);
        }

        WorldPackets::Chat::Chat packet;
        packet.Initialize(Type, Language, Sender, Receiver, text, AchievementId, "", Locale);
        packet.Write();
        player->SendDirectMessage(packet.GetRawPacket());
        return;
    }

    if (Language == LANG_UNIVERSAL || Language == LANG_ADDON || Language == LANG_ADDON_LOGGED || player->CanUnderstandLanguage(Language))
    {
        player->SendDirectMessage(UntranslatedPacket.GetRawPacket());
        return;
    }

    if (!TranslatedPacket)
    {
        // Locale lookup on a logging-out player would null-deref m_session.
        // Use DEFAULT_LOCALE as fallback — slightly stale text is far
        // better than a world-thread crash. This same surface produced
        // the SendDirectMessage prod crash earlier.
        LocaleConstant loc = player->GetSession()
                           ? player->GetSession()->GetSessionDbcLocale()
                           : DEFAULT_LOCALE;
        TranslatedPacket.emplace();
        TranslatedPacket->Initialize(Type, Language, Sender, Receiver, sLanguageMgr->Translate(Text, Language, loc),
            AchievementId, "", Locale);
        TranslatedPacket->Write();
    }

    player->SendDirectMessage(TranslatedPacket->GetRawPacket());
}

ChatPacketSender* BroadcastTextBuilder::operator()(LocaleConstant locale) const
{
    BroadcastTextEntry const* bct = sBroadcastTextStore.LookupEntry(_textId);
    Unit const* unitSender = Object::ToUnit(_source);
    uint8 const gender = unitSender ? unitSender->GetGender() : GENDER_UNKNOWN;
    uint32 soundKitId = bct ? bct->SoundKitID[gender == GENDER_FEMALE ? 1 : 0] : 0;

    return new ChatPacketSender(_msgType,
        bct ? Language(bct->LanguageID) : LANG_UNIVERSAL,
        _source,
        _target,
        bct ? DB2Manager::GetBroadcastTextValue(bct, locale, _gender) : "",
        _achievementId,
        locale,
        bct ? bct->ID : 0,
        bct ? bct->EmotesID : 0,
        soundKitId,
        SoundKitPlayType::Normal,
        bct ? bct->ConditionID : 0
    );
}

ChatPacketSender* CustomChatTextBuilder::operator()(LocaleConstant locale) const
{
    return new ChatPacketSender(_msgType, _language, _source, _target, _text, 0, locale);
}

ChatPacketSender* TrinityStringChatBuilder::operator()(LocaleConstant locale) const
{
    char const* text = sObjectMgr->GetTrinityString(_textId, locale);

    if (_args)
    {
        // we need copy va_list before use or original va_list will corrupted
        va_list ap;
        va_copy(ap, *_args);

        static size_t const BufferSize = 2048;
        char strBuffer[BufferSize];
        vsnprintf(strBuffer, BufferSize, text, ap);
        va_end(ap);

        return new ChatPacketSender(_msgType, LANG_UNIVERSAL, _source, _target, strBuffer, 0, locale);
    }

    return new ChatPacketSender(_msgType, LANG_UNIVERSAL, _source, _target, text, 0, locale);
}

ChatPacketSender* CreatureTextTextBuilder::operator()(LocaleConstant locale) const
{
    return new ChatPacketSender(_msgType, _language, _talker, _target, sCreatureTextMgr->GetLocalizedChatString(_source->GetEntry(), _gender, _textGroup, _textId, locale), 0, locale,
        _broadcastTextId, _emoteId, _soundKitId, _soundKitPlayType, _playerConditionId);
}
}
