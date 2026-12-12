// BotCustomizationRoll.h: picks one choice per customization option for a new bot so that core's
// WorldSession::ValidateAppearance accepts it. Header only, no game types.
#pragma once

#include "Define.h"

#include <algorithm>
#include <random>
#include <set>
#include <utility>
#include <vector>

namespace Playerbot::V2
{

struct CustomizationRollChoice
{
    uint32 id = 0;
    // One entry per option the choice depends on: the choices of which at least one must be selected.
    std::vector<std::vector<uint32>> needsOneOf;
};

struct CustomizationRollOption
{
    uint32 id = 0;
    std::vector<CustomizationRollChoice> choices;   // already filtered to what a bot may use
};

// A choice is offered only once its dependencies are already selected, so options are rolled in
// passes until a pass adds nothing. An option with no offerable choice is left out (core accepts that).
// Result is (option, choice) pairs sorted by option id.
template <typename Rng>
std::vector<std::pair<uint32, uint32>> RollCustomizationChoices(std::vector<CustomizationRollOption> const& options, Rng& rng)
{
    std::vector<std::pair<uint32, uint32>> out;
    std::set<uint32> done;
    auto selected = [&](uint32 choiceId) { return std::ranges::any_of(out, [&](auto const& p) { return p.second == choiceId; }); };

    for (bool progress = true; progress;)
    {
        progress = false;
        for (CustomizationRollOption const& opt : options)
        {
            if (done.count(opt.id))
                continue;
            std::vector<uint32> candidates;
            for (CustomizationRollChoice const& c : opt.choices)
            {
                bool met = true;
                for (std::vector<uint32> const& anyOf : c.needsOneOf)
                    if (!std::ranges::any_of(anyOf, selected))
                    {
                        met = false;
                        break;
                    }
                if (met)
                    candidates.push_back(c.id);
            }
            if (candidates.empty())
                continue;   // may become offerable after another option is rolled
            std::uniform_int_distribution<size_t> pick(0, candidates.size() - 1);
            out.emplace_back(opt.id, candidates[pick(rng)]);
            done.insert(opt.id);
            progress = true;
        }
    }
    std::ranges::sort(out);
    return out;
}

// `.playerbot create Name,Surname,race,class,gender,v1,v2,...`: the appearance a GM asks for. `options` are in the order the
// character creator shows them, each option's choices too; wanted[i] is the 1-based number of the choice for options[i]
// (0 or no value = rolled). The rolled options still honour the dependencies of the chosen ones (a hair colour that exists
// for one hair style only), so the roll is retried until every chosen value fits.
enum class CustomizationPickError
{
    None,
    TooManyValues,      // more values than the race/sex has options
    ValueOutOfRange,    // wanted[option] is above the number of choices of that option
    DependencyUnmet,    // wanted[option] needs a choice of another option that the other values rule out
};

struct CustomizationPickResult
{
    CustomizationPickError error = CustomizationPickError::None;
    size_t option = 0;                                  // index into `options` the error is about
    std::vector<std::pair<uint32, uint32>> choices;     // (option id, choice id), sorted by option id
};

template <typename Rng>
CustomizationPickResult PickCustomizationChoices(std::vector<CustomizationRollOption> const& options,
    std::vector<uint32> const& wanted, Rng& rng)
{
    CustomizationPickResult result;
    if (wanted.size() > options.size())
    {
        result.error = CustomizationPickError::TooManyValues;
        result.option = options.size();
        return result;
    }

    std::vector<CustomizationRollOption> restricted = options;
    std::vector<std::pair<uint32, uint32>> fixed;   // (option id, choice id) the GM chose
    for (size_t i = 0; i < wanted.size(); ++i)
    {
        if (!wanted[i])
            continue;
        if (wanted[i] > options[i].choices.size())
        {
            result.error = CustomizationPickError::ValueOutOfRange;
            result.option = i;
            return result;
        }
        restricted[i].choices = { options[i].choices[wanted[i] - 1] };
        fixed.emplace_back(options[i].id, restricted[i].choices.front().id);
    }

    for (int attempt = 0; attempt < 64; ++attempt)
    {
        std::vector<std::pair<uint32, uint32>> rolled = RollCustomizationChoices(restricted, rng);
        auto const missing = std::ranges::find_if(fixed, [&](auto const& f)
        {
            return std::ranges::find(rolled, f) == rolled.end();
        });
        if (missing == fixed.end())
        {
            result.choices = std::move(rolled);
            return result;
        }
        if (attempt == 63)
        {
            result.error = CustomizationPickError::DependencyUnmet;
            result.option = size_t(std::ranges::find_if(options, [&](auto const& o) { return o.id == missing->first; }) - options.begin());
        }
    }
    return result;
}

} // namespace Playerbot::V2
