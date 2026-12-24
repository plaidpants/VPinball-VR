// license:GPLv3+

#pragma once

#include <cctype>
#include <string>
#include <vector>

// Many tables come with a VR cabinet, backglass and room, which must be enabled by editing a constant of their script:
//    Const VRRoom = 0   '0 - VR Room off, 1 - 360 Room, 2 - Minimal Room, 3 - Ultra Minimal
// Newer tables detect that they are played in VR. This does the same for the other ones, by selecting the room in the script.
namespace VRRoomScript
{

namespace Detail
{
inline std::string Lower(std::string s)
{
   for (char& c : s)
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   return s;
}

inline bool IsWord(const char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

inline size_t SkipSpaces(const std::string& s, size_t pos)
{
   while (pos < s.length() && (s[pos] == ' ' || s[pos] == '\t'))
      pos++;
   return pos;
}

// Skip a keyword (lower case) and the spaces after it
inline bool SkipKeyword(const std::string& s, size_t& pos, const std::string& word)
{
   if (s.compare(pos, word.length(), word) != 0 || (pos + word.length() < s.length() && IsWord(s[pos + word.length()])))
      return false;
   pos = SkipSpaces(s, pos + word.length());
   return true;
}

inline bool SkipName(const std::string& s, size_t& pos)
{
   for (const char* const name : { "vrroom", "vr_room", "vrroomchoice", "vr_roomchoice", "vr_room_choice", "vrroom_choice" })
      if (SkipKeyword(s, pos, name))
         return true;
   return false;
}

// If the (lower case) line sets the VR room to off, returns true with the position of the value
inline bool FindDisabledRoom(const std::string& line, size_t& valuePos, size_t& valueLength)
{
   size_t pos = SkipSpaces(line, 0);
   if (!SkipKeyword(line, pos, "public"))
      SkipKeyword(line, pos, "private");
   if (SkipKeyword(line, pos, "dim"))
   {
      if (!SkipName(line, pos) || pos >= line.length() || line[pos] != ':')
         return false;
      pos = SkipSpaces(line, pos + 1);
   }
   else
      SkipKeyword(line, pos, "const");
   if (!SkipName(line, pos) || pos >= line.length() || line[pos] != '=')
      return false;
   pos = SkipSpaces(line, pos + 1);
   valuePos = pos;
   if (!SkipKeyword(line, pos, "0") && !SkipKeyword(line, pos, "false"))
      return false;
   valueLength = line[valuePos] == '0' ? 1 : 5;
   return pos >= line.length() || line[pos] == '\'' || line[pos] == ':' || line[pos] == '\r';
}

// The number of the minimal room in a comment listing the choices, 0 if there is none
inline int FindMinimalRoom(const std::string& comment)
{
   std::vector<size_t> options;
   for (size_t i = 0; i < comment.length(); i++)
      if (std::isdigit(static_cast<unsigned char>(comment[i])) && (i == 0 || (!IsWord(comment[i - 1]) && comment[i - 1] != '.'))
         && (i + 1 >= comment.length() || (!IsWord(comment[i + 1]) && comment[i + 1] != '.')))
         options.push_back(i);
   for (size_t i = 0; i < options.size(); i++)
   {
      const std::string label = comment.substr(options[i] + 1, (i + 1 < options.size() ? options[i + 1] : comment.length()) - options[i] - 1);
      if (comment[options[i]] != '0' && label.find("minimal") != std::string::npos && label.find("ultra") == std::string::npos)
         return comment[options[i]] - '0';
   }
   return 0;
}
}

// Enable the VR cabinet and room of the table if its script has them disabled. The minimal room is preferred: it has the full machine, without the cost of a detailed
// room. Returns the line which was modified (as it was, then as it is), or an empty string if there was nothing to do.
inline std::string Enable(std::string& script)
{
   const std::string lower = Detail::Lower(script);
   if (lower.find("renderingmode") != std::string::npos) // Already adapts itself
      return std::string();
   struct Line
   {
      size_t start, length;
   };
   std::vector<Line> lines;
   for (size_t pos = 0; pos < lower.length();)
   {
      size_t end = lower.find('\n', pos);
      if (end == std::string::npos)
         end = lower.length();
      lines.push_back({ pos, end - pos });
      pos = end + 1;
   }
   for (size_t i = 0; i < lines.size(); i++)
   {
      const std::string line = lower.substr(lines[i].start, lines[i].length);
      size_t pos = Detail::SkipSpaces(line, 0);
      if (!Detail::SkipKeyword(line, pos, "public"))
         Detail::SkipKeyword(line, pos, "private");
      if (Detail::SkipKeyword(line, pos, "sub") || Detail::SkipKeyword(line, pos, "function"))
         break; // Options are at the top of the script
      size_t valuePos = 0, valueLength = 0;
      if (!Detail::FindDisabledRoom(line, valuePos, valueLength))
         continue;
      // The choices are usually listed on the same line, or around it
      const auto comment = [&](const size_t index)
      {
         const std::string text = lower.substr(lines[index].start, lines[index].length);
         const size_t quote = text.find('\'');
         return quote == std::string::npos ? std::string() : text.substr(quote + 1);
      };
      int room = 0;
      if (valueLength == 1)
      {
         room = Detail::FindMinimalRoom(comment(i));
         for (size_t k = 1; k <= 4 && room == 0; k++)
            for (const size_t j : { i + k, i - k })
               if (j < lines.size() && room == 0 && lower[Detail::SkipSpaces(lower, lines[j].start)] == '\'')
                  room = Detail::FindMinimalRoom(comment(j));
      }
      const std::string value = valueLength == 1 ? std::to_string(room == 0 ? 1 : room) : std::string("True");
      std::string before = script.substr(lines[i].start, lines[i].length);
      script.replace(lines[i].start + valuePos, valueLength, value);
      while (!before.empty() && (before.back() == '\r' || before.back() == ' ' || before.back() == '\t'))
         before.pop_back();
      return before + " -> " + value;
   }
   return std::string();
}

}
