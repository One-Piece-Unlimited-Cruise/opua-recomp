using System.Text;

namespace OpuaRecomp.Setup.Common.Disc;

/// <summary>
/// The WHATWG shift_jis decoder, which nod uses (through encoding_rs) to name FST entries: the ROUJAF disc has
/// full-width names such as <c>sound/msn_ｌｓｔ_100.brstm</c>. The double-byte table is generated
/// (<c>SjisTable.g.cs</c>, <c>tools/gen-sjis-table.mjs</c>); invalid sequences become U+FFFD as in encoding_rs.
/// </summary>
internal static partial class ShiftJis
{
    public static string Decode(ReadOnlySpan<byte> bytes)
    {
        var text = new StringBuilder(bytes.Length);
        var i = 0;
        while (i < bytes.Length)
        {
            var lead = bytes[i];
            if (lead <= 0x80)
            {
                text.Append((char)lead);
                i++;
                continue;
            }
            if (lead is >= 0xA1 and <= 0xDF)
            {
                text.Append((char)(0xFF61 + lead - 0xA1));
                i++;
                continue;
            }
            if (lead is not (>= 0x81 and <= 0x9F or >= 0xE0 and <= 0xFC) || i + 1 >= bytes.Length)
            {
                text.Append('\uFFFD');
                i++;
                continue;
            }

            var trail = bytes[i + 1];
            char mapped = '\0';
            if (trail is >= 0x40 and <= 0x7E or >= 0x80 and <= 0xFC)
            {
                var row = lead <= 0x9F ? lead - 0x81 : lead - 0xE0 + 31;
                var column = trail < 0x7F ? trail - 0x40 : trail - 0x41;
                mapped = (char)DoubleByte[row * 188 + column];
            }
            if (mapped != '\0')
            {
                text.Append(mapped);
                i += 2;
                continue;
            }
            // An unmapped pair is one error; an ASCII trail byte is read again on its own (WHATWG "prepend").
            text.Append('\uFFFD');
            i += trail < 0x80 ? 1 : 2;
        }
        return text.ToString();
    }
}
