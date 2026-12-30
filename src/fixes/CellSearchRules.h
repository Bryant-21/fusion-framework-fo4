#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace fusionfixes::cellsearch {
    // What a plugin file has at its current place: a record, or the head of a group with its label and type.
    struct Entry {
        std::uint32_t form = 0;    // 0: the file has ended or could not be read
        std::uint32_t length = 0;  // of a group: with its head
        std::uint32_t flags = 0;   // of a group: its label
        std::uint32_t id = 0;      // of a group: its type
        std::uint32_t offset = 0;

        std::uint32_t Label() const { return flags; }
        std::uint32_t Type() const { return id; }
        std::uint32_t End() const { return offset + length; }
    };

    constexpr std::uint32_t Name(const char (&a_text)[5])
    {
        return static_cast<std::uint32_t>(a_text[0]) | static_cast<std::uint32_t>(a_text[1]) << 8 | static_cast<std::uint32_t>(a_text[2]) << 16 |
               static_cast<std::uint32_t>(a_text[3]) << 24;
    }
    constexpr auto kGroup = Name("GRUP");
    constexpr auto kCell = Name("CELL");
    constexpr auto kTempLod = Name("TLOD");
    constexpr std::uint32_t kPersistent = 0x400;
    constexpr std::uint32_t kGroupHead = 24;

    // The labels of the block (32 x 32 cells) and the sub-block (8 x 8) of a cell.
    constexpr std::uint32_t Label(std::int32_t a_x, std::int32_t a_y, int a_shift)
    {
        return static_cast<std::uint32_t>(static_cast<std::uint16_t>(a_y >> a_shift)) | static_cast<std::uint32_t>(static_cast<std::uint16_t>(a_x >> a_shift)) << 16;
    }

    struct Target {
        std::int32_t x;
        std::int32_t y;
        std::uint32_t block = Label(x, y, 5);
        std::uint32_t subBlock = Label(x, y, 3);
    };

    enum class Step { Enter, PassGroup, Cell, Stop };

    // The game's search, one entry at a time.
    constexpr Step StepAt(const Entry& a_entry, const Target& a_target)
    {
        if (a_entry.form == kCell)
            return Step::Cell;
        if (a_entry.form == kTempLod)
            return Step::Enter;
        if (a_entry.form != kGroup)
            return Step::Stop;
        switch (a_entry.Type()) {
        case 1:  // the world's children
            return Step::Enter;
        case 4:  // block; the game takes the sub-block's label too
            return a_entry.Label() == a_target.block || a_entry.Label() == a_target.subBlock ? Step::Enter : Step::PassGroup;
        case 5:  // sub-block
            return a_entry.Label() == a_target.subBlock ? Step::Enter : Step::PassGroup;
        case 6:  // a cell's children
        case 8:
        case 9:
            return Step::PassGroup;
        default:
            return Step::Stop;
        }
    }

    enum class Result { Found, Missing, Unsure };

    // Reader: Current(), Next() (into a group or past a record), PassGroup(), Go(offset), AtEnd(), IsCell(x, y).
    // Walks the sub-block the reader stands at the head of. Empty: not in it, go on with the next one.
    template <class Reader>
    std::optional<Result> WalkSubBlock(Reader& a_reader, const Target& a_target, std::uint32_t a_end)
    {
        for (auto entry = a_reader.Current(); entry.offset < a_end; entry = a_reader.Current()) {
            switch (StepAt(entry, a_target)) {
            case Step::Cell:
                if (a_reader.IsCell(a_target.x, a_target.y))
                    return Result::Found;
                [[fallthrough]];
            case Step::Enter:
                a_reader.Next();
                break;
            case Step::PassGroup:
                a_reader.PassGroup();
                break;
            case Step::Stop:
                return Result::Missing;
            }
        }
        // A group that ends elsewhere than its parent: the next sub-block of the table is not what the game would read next.
        return a_reader.Current().offset == a_end ? std::nullopt : std::optional{ Result::Unsure };
    }

    // Where a plugin keeps the cells of one world.
    class Blocks {
    public:
        // From the first entry after the world's record. Empty: the file could not be read to its end this time.
        template <class Reader>
        static std::optional<Blocks> Read(Reader& a_reader)
        {
            Blocks blocks;
            for (;;) {
                const auto entry = a_reader.Current();
                if (entry.form == 0 && !a_reader.AtEnd())
                    return std::nullopt;
                const bool inBlock = !blocks._blocks.empty() && entry.offset < blocks._blocks.back().end;
                const bool group = entry.form == kGroup;
                if (group && entry.length < kGroupHead)
                    return Unusual();
                if (inBlock) {
                    // Anything else here ends the game's search only for some cells.
                    if (!group || entry.Type() != 5 || entry.End() > blocks._blocks.back().end)
                        return Unusual();
                    blocks._blocks.back().subBlocks.push_back({ entry.Label(), entry.offset, entry.End() });
                    a_reader.PassGroup();
                } else if (group && entry.Type() == 4) {
                    blocks._blocks.push_back({ entry.Label(), entry.End(), {} });
                    a_reader.Next();
                } else if (group && (entry.Type() == 6 || entry.Type() == 8 || entry.Type() == 9)) {
                    a_reader.PassGroup();
                } else if ((group && entry.Type() == 1) || entry.form == kTempLod || (entry.form == kCell && entry.flags & kPersistent)) {
                    a_reader.Next();
                } else if (entry.form == kCell || (group && entry.Type() == 5)) {
                    return Unusual();
                } else {
                    return blocks;
                }
            }
        }

        // Leaves the reader at the cell when it is found.
        template <class Reader>
        Result Find(Reader& a_reader, const Target& a_target) const
        {
            if (!_usable)
                return Result::Unsure;
            for (const auto& block : _blocks) {
                if (block.label != a_target.block && block.label != a_target.subBlock)
                    continue;
                for (const auto& subBlock : block.subBlocks) {
                    if (subBlock.label != a_target.subBlock)
                        continue;
                    if (!a_reader.Go(subBlock.offset))
                        return Result::Unsure;
                    if (const auto result = WalkSubBlock(a_reader, a_target, subBlock.end))
                        return *result;
                }
            }
            return Result::Missing;
        }

        bool Usable() const { return _usable; }

    private:
        struct SubBlock {
            std::uint32_t label;
            std::uint32_t offset;
            std::uint32_t end;
        };
        struct Block {
            std::uint32_t label;
            std::uint32_t end;
            std::vector<SubBlock> subBlocks;
        };

        static Blocks Unusual()
        {
            Blocks blocks;
            blocks._usable = false;
            return blocks;
        }

        std::vector<Block> _blocks;
        bool _usable = true;
    };
}
