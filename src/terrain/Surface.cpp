// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0 AND MIT

#include "gargantuan/terrain/Surface.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <new>
#include <numeric>
#include <utility>

// The MC33 pattern data and case selection below adapt MC33++ v5.4,
// source/MC33_LookUpTable.h and the case-selection part of source/MC33.cpp
// at dvega68/MC33_cpp_library commit 252dabd7ea6dea3d0529e66b047adbe878caf2fa.
// Table authors David Vega and Javier Abache. See Vega, Abache, and Coll,
// JCGT 8(3), 2019, https://jcgt.org/published/0008/03/01/.
//
// MIT License
//
// Copyright (c) 2019 David E. Vega M.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of the MC33++ library code and associated documentation files (the "Software"),
// to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
// sell copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

namespace gargantuan::terrain {
	namespace {
		constexpr int MaximumSide = 64;
		constexpr std::size_t MaximumCellCount = MaximumSide * MaximumSide * MaximumSide;
		constexpr std::size_t MaximumVertexCount =
			3 * (MaximumSide + 1) * (MaximumSide + 1) * (MaximumSide + 1) + MaximumCellCount;
		constexpr std::size_t MaximumIndexCount = MaximumCellCount * 12 * 3;
		constexpr std::uint32_t MissingIndex = std::numeric_limits<std::uint32_t>::max();
		constexpr std::uint8_t InteriorAxis = 3;

		constexpr std::array<std::uint16_t, 2310> Patterns{
			0x0000, 0x0885, 0x0886, 0x0895, 0x0883, 0x1816, 0x089D, 0x0943,
			0x0884, 0x0897, 0x1814, 0x0916, 0x0891, 0x094C, 0x091F, 0x048F,
			0x0882, 0x089B, 0x1808, 0x0934, 0x2803, 0x3817, 0x3814, 0x0525,
			0x180E, 0x0928, 0x4802, 0x049D, 0x3815, 0x0541, 0x6004, 0x0110,
			0x0881, 0x180A, 0x0899, 0x0922, 0x1806, 0x4800, 0x0913, 0x0499,
			0x2802, 0x380E, 0x3811, 0x053D, 0x380D, 0x6002, 0x0521, 0x010D,
			0x088B, 0x0946, 0x0937, 0x0493, 0x3813, 0x6003, 0x0545, 0x012E,
			0x380F, 0x0531, 0x600A, 0x011C, 0x5001, 0x3001, 0x3009, 0x0087,
			0x0880, 0x2801, 0x1804, 0x3807, 0x088F, 0x380B, 0x092B, 0x0539,
			0x1802, 0x3806, 0x4806, 0x6001, 0x0925, 0x051D, 0x0495, 0x010A,
			0x1812, 0x380A, 0x4805, 0x6009, 0x3816, 0x5002, 0x6008, 0x3010,
			0x4801, 0x6000, 0x7000, 0x4003, 0x6006, 0x3004, 0x4007, 0x1010,
			0x0889, 0x3808, 0x093A, 0x052D, 0x0949, 0x6005, 0x0491, 0x0131,
			0x380C, 0x5000, 0x600B, 0x3012, 0x0549, 0x3002, 0x0119, 0x008D,
			0x0907, 0x0535, 0x04A1, 0x013D, 0x0529, 0x3005, 0x0140, 0x0093,
			0x6007, 0x3000, 0x4004, 0x1000, 0x3003, 0x2000, 0x100C, 0x007f,
			0x0380, 0x0109, 0x021A, 0x0B32, 0x0945, 0x0748, 0x07B6, 0x06A5,
			0x1189, 0x0138, 0x129A, 0x0092, 0x1B3A, 0x031A, 0x12B0, 0x0B80,
			0x1045, 0x0105, 0x1975, 0x0987, 0x1340, 0x0374, 0x1BA5, 0x07B5,
			0x1486, 0x0B68, 0x1615, 0x0216, 0x1726, 0x0732, 0x146A, 0x094A,
			0x1945, 0x0038, 0x1109, 0x0748, 0x16A5, 0x0109, 0x1945, 0x021A,
			0x16A5, 0x032B, 0x17B6, 0x021A, 0x17B6, 0x0038, 0x1B32, 0x0748,
			0x121A, 0x0038, 0x1B32, 0x0109, 0x16A5, 0x0874, 0x1945, 0x07B6,
			0x1905, 0x1035, 0x1453, 0x0843, 0x1974, 0x1917, 0x1871, 0x0081,
			0x1605, 0x1950, 0x116A, 0x0106, 0x1A45, 0x1942, 0x124A, 0x0192,
			0x13A5, 0x1B56, 0x132A, 0x0B35, 0x11A6, 0x17B2, 0x1217, 0x0671,
			0x1786, 0x1806, 0x1B60, 0x03B0, 0x1834, 0x1324, 0x1742, 0x0B72,
			0x123A, 0x138A, 0x11A8, 0x0018, 0x1129, 0x12B9, 0x109B, 0x030B,
			0x14A5, 0x1A86, 0x148A, 0x0768, 0x1B65, 0x1794, 0x17B9, 0x059B,
			0x16A5, 0x0380, 0x17B6, 0x0109, 0x121A, 0x0748, 0x1945, 0x0B32,
			0x10A5, 0x1805, 0x1863, 0x1685, 0x16A3, 0x03A0, 0x1796, 0x11B6,
			0x1169, 0x1970, 0x17B0, 0x00B1, 0x174A, 0x17A2, 0x1872, 0x1A41,
			0x1481, 0x0182, 0x12B5, 0x1B34, 0x1943, 0x15B4, 0x1592, 0x0293,
			0x1B9A, 0x1930, 0x09B3, 0x180A, 0x101A, 0x0B8A, 0x189B, 0x1B12,
			0x0B91, 0x128A, 0x1382, 0x09A8, 0x1246, 0x1419, 0x0421, 0x18A5,
			0x1485, 0x0BA8, 0x1026, 0x1067, 0x0078, 0x1845, 0x1538, 0x0135,
			0x176A, 0x1A87, 0x098A, 0x1715, 0x11B2, 0x017B, 0x1175, 0x1708,
			0x0710, 0x1426, 0x1832, 0x0248, 0x106A, 0x1460, 0x010A, 0x1149,
			0x1174, 0x0371, 0x142B, 0x174B, 0x0024, 0x12A5, 0x1532, 0x0735,
			0x1635, 0x136B, 0x0153, 0x1695, 0x1609, 0x0206, 0x1935, 0x1390,
			0x0753, 0x13B6, 0x1360, 0x0406, 0x19BA, 0x17B4, 0x0B94, 0x17A6,
			0x171A, 0x0317, 0x1A25, 0x1245, 0x0042, 0x1965, 0x19B6, 0x08B9,
			0x146A, 0x1A94, 0x0380, 0x16A5, 0x1189, 0x0138, 0x16A5, 0x180B,
			0x002B, 0x1BA5, 0x157B, 0x0038, 0x1615, 0x1621, 0x0803, 0x16A5,
			0x1034, 0x0374, 0x18B6, 0x1648, 0x0109, 0x1BA5, 0x17B5, 0x0109,
			0x129A, 0x17B6, 0x0092, 0x17B6, 0x1189, 0x0138, 0x1726, 0x1732,
			0x0109, 0x1045, 0x17B6, 0x0105, 0x129A, 0x1209, 0x0748, 0x1975,
			0x121A, 0x0879, 0x1486, 0x121A, 0x08B6, 0x131A, 0x1B3A, 0x0874,
			0x121A, 0x1374, 0x0403, 0x1615, 0x1216, 0x0874, 0x1945, 0x12B0,
			0x0B80, 0x1945, 0x1B3A, 0x031A, 0x146A, 0x194A, 0x032B, 0x1975,
			0x1987, 0x02B3, 0x1045, 0x1510, 0x0B32, 0x1945, 0x1726, 0x0732,
			0x136A, 0x190A, 0x1094, 0x1804, 0x1684, 0x1386, 0x03A0, 0x1895,
			0x11A5, 0x136A, 0x1591, 0x13A1, 0x1863, 0x0856, 0x10A5, 0x1AB6,
			0x102A, 0x1A2B, 0x186B, 0x1568, 0x0058, 0x10A5, 0x1785, 0x187B,
			0x138B, 0x1A3B, 0x103A, 0x0058, 0x1685, 0x1236, 0x1321, 0x1031,
			0x1501, 0x1805, 0x0863, 0x10A5, 0x1456, 0x1376, 0x1674, 0x1054,
			0x13A0, 0x0A36, 0x1496, 0x1948, 0x1098, 0x1B08, 0x110B, 0x161B,
			0x0169, 0x1795, 0x11A5, 0x11BA, 0x1915, 0x1097, 0x1B07, 0x00B1,
			0x19A6, 0x16A2, 0x1B62, 0x10B2, 0x17B0, 0x1970, 0x0796, 0x1796,
			0x113B, 0x1B38, 0x17B8, 0x1978, 0x1169, 0x01B6, 0x1796, 0x1730,
			0x1032, 0x1102, 0x1612, 0x1916, 0x0970, 0x1165, 0x1745, 0x1756,
			0x1704, 0x1B61, 0x10B1, 0x0B07, 0x149A, 0x1208, 0x1809, 0x1489,
			0x174A, 0x127A, 0x0728, 0x19A5, 0x175A, 0x11A9, 0x1819, 0x1218,
			0x1728, 0x027A, 0x14A6, 0x18B2, 0x12B6, 0x1A26, 0x11A4, 0x1814,
			0x0182, 0x141A, 0x1B7A, 0x17B3, 0x1873, 0x1183, 0x1481, 0x04A7,
			0x141A, 0x1014, 0x1103, 0x1213, 0x1723, 0x1A27, 0x04A7, 0x1645,
			0x1415, 0x1746, 0x1276, 0x1872, 0x1182, 0x0814, 0x1925, 0x1B84,
			0x1480, 0x1940, 0x1290, 0x1B52, 0x05B4, 0x19A5, 0x1319, 0x191A,
			0x1B5A, 0x145B, 0x134B, 0x0439, 0x1B6A, 0x1B46, 0x12BA, 0x192A,
			0x1329, 0x1439, 0x034B, 0x12B5, 0x1398, 0x1387, 0x1B37, 0x15B7,
			0x1925, 0x0293, 0x1B45, 0x1125, 0x1210, 0x1320, 0x1430, 0x1B34,
			0x0B52, 0x1265, 0x1574, 0x1567, 0x1347, 0x1943, 0x1293, 0x0925,
			0x136A, 0x190A, 0x13A0, 0x1684, 0x0386, 0x1685, 0x136A, 0x1895,
			0x113A, 0x0863, 0x10A5, 0x1856, 0x102A, 0x186B, 0x0058, 0x10A5,
			0x1785, 0x1058, 0x1A3B, 0x003A, 0x1685, 0x1236, 0x1863, 0x1501,
			0x0805, 0x10A5, 0x1A36, 0x1054, 0x1376, 0x03A0, 0x1496, 0x1169,
			0x1B08, 0x110B, 0x061B, 0x1795, 0x11BA, 0x10B1, 0x1097, 0x0B07,
			0x19A6, 0x1796, 0x10B2, 0x17B0, 0x0970, 0x1796, 0x113B, 0x161B,
			0x1978, 0x0169, 0x1796, 0x1126, 0x1730, 0x1970, 0x0916, 0x1165,
			0x1704, 0x1B07, 0x1B61, 0x00B1, 0x149A, 0x1208, 0x1728, 0x174A,
			0x027A, 0x1A75, 0x127A, 0x1819, 0x1218, 0x0728, 0x14A6, 0x18B2,
			0x1182, 0x11A4, 0x0814, 0x174A, 0x1B7A, 0x1183, 0x1481, 0x0A41,
			0x141A, 0x1014, 0x1723, 0x1A27, 0x04A7, 0x1415, 0x1276, 0x1814,
			0x1872, 0x0182, 0x1925, 0x1B84, 0x15B4, 0x1290, 0x0B52, 0x1AB5,
			0x1319, 0x1439, 0x145B, 0x034B, 0x1B46, 0x192A, 0x134B, 0x1329,
			0x0439, 0x12B5, 0x1398, 0x1293, 0x15B7, 0x0925, 0x12B5, 0x1125,
			0x1430, 0x1B34, 0x05B4, 0x1265, 0x1925, 0x1734, 0x1943, 0x0293,
			0x1945, 0x121A, 0x07B6, 0x12B3, 0x1874, 0x0109, 0x16A5, 0x1B32,
			0x0874, 0x1945, 0x121A, 0x0038, 0x1945, 0x17B6, 0x0038, 0x16A5,
			0x1B32, 0x0109, 0x16A5, 0x1109, 0x0748, 0x121A, 0x17B6, 0x0380,
			0x1B65, 0x19B5, 0x121A, 0x1794, 0x0B97, 0x1B92, 0x1874, 0x1B30,
			0x19B0, 0x0912, 0x14A5, 0x1A86, 0x1B32, 0x1876, 0x08A4, 0x1945,
			0x138A, 0x1801, 0x1A81, 0x0A23, 0x1B65, 0x1380, 0x1794, 0x1B97,
			0x09B5, 0x16A5, 0x1129, 0x1B92, 0x1B30, 0x09B0, 0x14A5, 0x1876,
			0x1109, 0x18A4, 0x0A86, 0x17B6, 0x123A, 0x18A3, 0x1801, 0x0A81,
			0x1A45, 0x17B6, 0x124A, 0x1219, 0x0429, 0x1109, 0x1483, 0x1243,
			0x12B7, 0x0427, 0x16A5, 0x1274, 0x12B7, 0x1483, 0x0243, 0x1A45,
			0x1038, 0x1219, 0x1429, 0x024A, 0x1945, 0x1806, 0x1678, 0x103B,
			0x060B, 0x1605, 0x1095, 0x116A, 0x132B, 0x0061, 0x1605, 0x1095,
			0x116A, 0x1748, 0x0061, 0x1786, 0x121A, 0x103B, 0x160B, 0x0068,
			0x1945, 0x11A6, 0x1716, 0x17B2, 0x0172, 0x132B, 0x1749, 0x1108,
			0x1718, 0x0179, 0x13A5, 0x1B56, 0x1748, 0x135B, 0x032A, 0x1905,
			0x121A, 0x1350, 0x1384, 0x0534, 0x1905, 0x1534, 0x17B6, 0x1384,
			0x0350, 0x13A5, 0x1B56, 0x1109, 0x132A, 0x035B, 0x16A5, 0x1749,
			0x1179, 0x1108, 0x0718, 0x11A6, 0x1380, 0x17B2, 0x1172, 0x0716,
			0x1C65, 0x1C5A, 0x17C4, 0x1C7B, 0x1C94, 0x1C19, 0x1C21, 0x1CA2,
			0x0CB6, 0x1C74, 0x1CB7, 0x1C2B, 0x11C9, 0x1C12, 0x1C09, 0x1C30,
			0x1C83, 0x0C48, 0x1CA5, 0x1C6A, 0x1C32, 0x1C83, 0x1C48, 0x1C54,
			0x1C76, 0x1CB7, 0x0C2B, 0x1AC5, 0x1C38, 0x1C23, 0x1CA2, 0x1C45,
			0x1C94, 0x1C19, 0x1C01, 0x0C80, 0x1C65, 0x19C5, 0x1CB6, 0x1C3B,
			0x1C03, 0x1C80, 0x17C4, 0x1C78, 0x0C94, 0x16C5, 0x1C6A, 0x1C95,
			0x1C09, 0x1C30, 0x1CB3, 0x1C2B, 0x1C12, 0x0CA1, 0x1C95, 0x1C6A,
			0x1C10, 0x1CA1, 0x1C48, 0x1C76, 0x1C87, 0x1C54, 0x0C09, 0x1C1A,
			0x17C6, 0x1C01, 0x1C80, 0x1C78, 0x1CB6, 0x1C3B, 0x1C23, 0x0CA2,
			0x1C65, 0x1CA6, 0x1C59, 0x11C2, 0x1CB2, 0x17C4, 0x1C7B, 0x1C94,
			0x0C1A, 0x1C2B, 0x11C9, 0x1C12, 0x1C49, 0x1C74, 0x1C87, 0x1C08,
			0x1C30, 0x0CB3, 0x1CA5, 0x1C54, 0x1C76, 0x1C48, 0x1C2A, 0x1C32,
			0x1CB3, 0x1C6B, 0x0C87, 0x1C45, 0x12CA, 0x1C84, 0x1C38, 0x1C23,
			0x1C59, 0x1C1A, 0x1C01, 0x0C90, 0x1C65, 0x1C03, 0x1C90, 0x1C59,
			0x1CB6, 0x17C4, 0x1C7B, 0x1C84, 0x0C38, 0x1CA5, 0x1C56, 0x1C09,
			0x1C30, 0x1CB3, 0x1C6B, 0x1C2A, 0x1C12, 0x0C91, 0x1CA5, 0x1C6A,
			0x1C54, 0x1C76, 0x1C87, 0x1C08, 0x11C9, 0x1C10, 0x0C49, 0x1CA6,
			0x17C6, 0x1C1A, 0x1C01, 0x1C80, 0x1C38, 0x1C23, 0x1CB2, 0x0C7B,
			0x1AC5, 0x1CA6, 0x1C94, 0x1C19, 0x1C21, 0x1CB2, 0x1C7B, 0x1C67,
			0x0C45, 0x1C2B, 0x11C9, 0x1C49, 0x1C74, 0x1CB7, 0x1C32, 0x1C83,
			0x1C08, 0x0C10, 0x1CA5, 0x1C56, 0x1C2A, 0x1C32, 0x1C83, 0x1C48,
			0x1C74, 0x1CB7, 0x0C6B, 0x1AC5, 0x12CA, 0x1C45, 0x1C84, 0x1C38,
			0x1C03, 0x1C90, 0x1C19, 0x0C21, 0x1C45, 0x1CB6, 0x1C3B, 0x1C03,
			0x1C90, 0x1C59, 0x1C84, 0x1C78, 0x0C67, 0x16C5, 0x1C2A, 0x13CB,
			0x1C6B, 0x1C95, 0x1C09, 0x1C10, 0x1CA1, 0x0C32, 0x16C5, 0x1C6A,
			0x1C95, 0x1C74, 0x17C8, 0x1C08, 0x1C10, 0x1CA1, 0x0C49, 0x1CA6,
			0x1C80, 0x1C78, 0x1C67, 0x1C1A, 0x1C21, 0x1CB2, 0x1C3B, 0x0C03,
			0x1A65, 0x1419, 0x11B2, 0x17B4, 0x04B1, 0x174B, 0x1149, 0x12B1,
			0x11B4, 0x0830, 0x12A5, 0x1485, 0x1B76, 0x1832, 0x0582, 0x1A25,
			0x1238, 0x1458, 0x1528, 0x0019, 0x1965, 0x1390, 0x1B63, 0x1693,
			0x0784, 0x1695, 0x112A, 0x1093, 0x1B36, 0x0396, 0x1495, 0x176A,
			0x110A, 0x1870, 0x07A0, 0x17A6, 0x1780, 0x11A0, 0x1A70, 0x03B2,
			0x1465, 0x1459, 0x121A, 0x1AB2, 0x1BA6, 0x17B6, 0x1476, 0x15A1,
			0x0951, 0x1084, 0x1748, 0x18B7, 0x1B83, 0x12B3, 0x1109, 0x1130,
			0x1123, 0x0904, 0x16A5, 0x132B, 0x1B83, 0x1874, 0x18B7, 0x1576,
			0x1547, 0x16B2, 0x0A62, 0x1945, 0x115A, 0x1038, 0x1023, 0x1201,
			0x1A21, 0x1519, 0x1908, 0x0498, 0x1465, 0x1380, 0x1890, 0x1984,
			0x1594, 0x1647, 0x1B67, 0x1783, 0x0B73, 0x16A5, 0x1A95, 0x19A1,
			0x1091, 0x1312, 0x1301, 0x1B32, 0x12A6, 0x0B26, 0x16A5, 0x1109,
			0x19A1, 0x1A95, 0x1754, 0x1765, 0x1874, 0x1490, 0x0840, 0x1BA6,
			0x1380, 0x1378, 0x173B, 0x167B, 0x1AB2, 0x11A2, 0x1230, 0x0120,
			0x1B9A, 0x09B8, 0x1426, 0x0024, 0x1375, 0x0135, 0x17A6, 0x1180,
			0x1781, 0x0A71, 0x1B42, 0x1129, 0x1492, 0x04B7, 0x1A35, 0x13A2,
			0x1853, 0x0584, 0x1965, 0x13B0, 0x10B6, 0x0069, 0x146A, 0x194A,
			0x1028, 0x082B, 0x17A5, 0x1189, 0x1381, 0x07BA, 0x1625, 0x1340,
			0x1743, 0x0521, 0x1846, 0x190A, 0x186B, 0x002A, 0x1795, 0x11BA,
			0x1789, 0x03B1, 0x1015, 0x1236, 0x1540, 0x0763, 0x126A, 0x1029,
			0x12A9, 0x1B62, 0x16B8, 0x1468, 0x1489, 0x0809, 0x19A5, 0x1789,
			0x1957, 0x11A9, 0x1A13, 0x1BA3, 0x1B37, 0x0387, 0x1405, 0x1756,
			0x1015, 0x1021, 0x1320, 0x1237, 0x1627, 0x0745, 0x146A, 0x1A94,
			0x1904, 0x1408, 0x1B80, 0x1B02, 0x1AB2, 0x0A6B, 0x1BA5, 0x1189,
			0x1138, 0x13B8, 0x18B7, 0x157B, 0x115A, 0x0195, 0x1465, 0x1156,
			0x1621, 0x1231, 0x1130, 0x1403, 0x1437, 0x0647, 0x19CA, 0x1AC6,
			0x190C, 0x102C, 0x12BC, 0x18CB, 0x184C, 0x046C, 0x1C95, 0x1CBA,
			0x1C7B, 0x1C57, 0x19C8, 0x1C38, 0x1C13, 0x01CA, 0x1C15, 0x12C6,
			0x1C21, 0x14C5, 0x1C76, 0x17C3, 0x1C03, 0x0C40, 0x1C46, 0x1C2A,
			0x1C94, 0x1CA9, 0x12C0, 0x1C80, 0x1CB8, 0x0BC6, 0x1CA5, 0x17C5,
			0x1CBA, 0x1C3B, 0x11C9, 0x13C1, 0x1C89, 0x08C7, 0x16C5, 0x12C6,
			0x123C, 0x174C, 0x137C, 0x10C4, 0x101C, 0x015C, 0x16B5, 0x1B80,
			0x15B0, 0x0150, 0x1786, 0x1189, 0x1126, 0x0681, 0x129A, 0x1974,
			0x1792, 0x0372, 0x14A5, 0x13BA, 0x13A4, 0x0340, 0x1975, 0x1902,
			0x1927, 0x072B, 0x116A, 0x1846, 0x1861, 0x0813, 0x176A, 0x1A90,
			0x17A0, 0x0370, 0x1B1A, 0x1140, 0x11B4, 0x074B, 0x1125, 0x1285,
			0x12B8, 0x0458, 0x1695, 0x1236, 0x1396, 0x0389, 0x1496, 0x1139,
			0x1369, 0x063B, 0x12A5, 0x1785, 0x1825, 0x0802, 0x1246, 0x1192,
			0x1429, 0x0038, 0x1945, 0x181A, 0x1180, 0x0B8A, 0x16A5, 0x1129,
			0x1B92, 0x089B, 0x16A5, 0x1749, 0x1179, 0x0371, 0x123A, 0x17B6,
			0x18A3, 0x09A8, 0x16A5, 0x1274, 0x172B, 0x0024, 0x1715, 0x17B2,
			0x1172, 0x0380, 0x19BA, 0x1794, 0x1B97, 0x0803, 0x1406, 0x121A,
			0x103B, 0x060B, 0x1905, 0x121A, 0x1350, 0x0753, 0x1345, 0x17B6,
			0x1384, 0x0135, 0x1945, 0x1786, 0x1068, 0x0260, 0x1246, 0x1384,
			0x1342, 0x0190, 0x1A45, 0x14A8, 0x18AB, 0x0019, 0x16B5, 0x15B9,
			0x112A, 0x09B8, 0x1495, 0x116A, 0x1617, 0x0713, 0x1786, 0x168A,
			0x1A89, 0x023B, 0x14A5, 0x1B76, 0x1A42, 0x0240, 0x1715, 0x1180,
			0x1817, 0x0B23, 0x19BA, 0x13B0, 0x10B9, 0x0784, 0x11A6, 0x1160,
			0x1064, 0x03B2, 0x1A35, 0x123A, 0x1537, 0x0019, 0x1B65, 0x1B53,
			0x1351, 0x0784, 0x1065, 0x1905, 0x1602, 0x0784, 0x1846, 0x1948,
			0x1980, 0x1901, 0x1863, 0x1362, 0x1132, 0x0103, 0x1AB5, 0x1159,
			0x11A5, 0x1190, 0x15B4, 0x14B8, 0x1048, 0x0094, 0x1685, 0x126A,
			0x1589, 0x11A5, 0x12B6, 0x16B8, 0x12A1, 0x0159, 0x19A5, 0x1A36,
			0x191A, 0x1A13, 0x1954, 0x1637, 0x1467, 0x0456, 0x126A, 0x1738,
			0x137B, 0x1789, 0x13B2, 0x1796, 0x169A, 0x02B6, 0x10A5, 0x1B6A,
			0x1745, 0x1756, 0x1540, 0x176B, 0x1A02, 0x0BA2, 0x1015, 0x1102,
			0x1203, 0x123B, 0x1058, 0x1857, 0x1B87, 0x0B38, 0x13BA, 0x1784,
			0x137B, 0x1738, 0x13A0, 0x10A9, 0x1409, 0x0480, 0x1B6A, 0x1BA2,
			0x1A64, 0x1B23, 0x1A41, 0x1140, 0x1310, 0x0321, 0x19A5, 0x1320,
			0x1021, 0x1237, 0x1019, 0x127A, 0x1A75, 0x091A, 0x1165, 0x1456,
			0x1467, 0x1478, 0x161B, 0x1B13, 0x18B3, 0x087B, 0x1265, 0x1809,
			0x1894, 0x1902, 0x1847, 0x1925, 0x1756, 0x0745, 0x1946, 0x1312,
			0x1013, 0x1621, 0x1803, 0x1961, 0x1498, 0x0908, 0x1945, 0x115A,
			0x1084, 0x1904, 0x1B80, 0x11B0, 0x1AB1, 0x0195, 0x16A5, 0x1195,
			0x1A15, 0x1891, 0x1281, 0x1B82, 0x1B26, 0x02A6, 0x16A5, 0x1764,
			0x1546, 0x1374, 0x1934, 0x1139, 0x119A, 0x095A, 0x12A6, 0x1B26,
			0x19A2, 0x17B6, 0x1392, 0x1893, 0x1837, 0x03B7, 0x16A5, 0x1B2A,
			0x16BA, 0x102B, 0x1754, 0x170B, 0x1407, 0x0765, 0x1B25, 0x178B,
			0x13B8, 0x157B, 0x1038, 0x1152, 0x1120, 0x0230, 0x194A, 0x1490,
			0x1840, 0x1380, 0x17A4, 0x1BA7, 0x1B73, 0x0783, 0x1BA6, 0x1130,
			0x1231, 0x1403, 0x1A21, 0x1B43, 0x164B, 0x0B2A, 0x1A95, 0x119A,
			0x1759, 0x121A, 0x1079, 0x1370, 0x1302, 0x0012, 0x1465, 0x13B8,
			0x178B, 0x1138, 0x167B, 0x1418, 0x1514, 0x0476, 0x1945, 0x1765,
			0x1754, 0x1267, 0x1827, 0x1028, 0x1089, 0x0849, 0x12C6, 0x1C19,
			0x11C0, 0x13C2, 0x180C, 0x18C3, 0x194C, 0x046C, 0x1AC5, 0x119C,
			0x14C9, 0x145C, 0x1ABC, 0x10C8, 0x1B8C, 0x01C0, 0x1CA5, 0x156C,
			0x12AC, 0x16BC, 0x1B8C, 0x11C9, 0x189C, 0x02C1, 0x1CA5, 0x1AC6,
			0x14C5, 0x16C7, 0x137C, 0x11C9, 0x113C, 0x09C4, 0x12CA, 0x1CB6,
			0x13BC, 0x178C, 0x167C, 0x189C, 0x19AC, 0x03C2, 0x1CA5, 0x154C,
			0x176C, 0x1AC6, 0x140C, 0x1BC2, 0x102C, 0x07CB, 0x1C15, 0x123C,
			0x101C, 0x18C3, 0x180C, 0x1BC7, 0x157C, 0x02CB, 0x1CBA, 0x1C38,
			0x17C4, 0x1BC7, 0x1C84, 0x1C90, 0x1CA9, 0x03C0, 0x16CA, 0x11C2,
			0x1C03, 0x12CB, 0x1C3B, 0x1C40, 0x1C64, 0x0AC1, 0x1AC5, 0x1C19,
			0x11C2, 0x13C0, 0x10C9, 0x1C37, 0x1C75, 0x02CA, 0x1C45, 0x17C6,
			0x178C, 0x1BC3, 0x16CB, 0x113C, 0x151C, 0x04C8, 0x1C45, 0x1C26,
			0x184C, 0x190C, 0x159C, 0x102C, 0x17C6, 0x08C7, 0x146C, 0x190C,
			0x184C, 0x13C0, 0x138C, 0x11C2, 0x162C, 0x09C1, 0x1C45, 0x10C9,
			0x14C8, 0x159C, 0x1B8C, 0x11AC, 0x1ABC, 0x01C0, 0x16C5, 0x16AC,
			0x15C9, 0x11CA, 0x189C, 0x12BC, 0x1B8C, 0x02C1, 0x16C5, 0x16AC,
			0x195C, 0x1A1C, 0x113C, 0x1C74, 0x137C, 0x09C4, 0x16CA, 0x12CB,
			0x17BC, 0x17C6, 0x19AC, 0x138C, 0x189C, 0x03C2, 0x16C5, 0x15CA,
			0x1BC6, 0x1AC2, 0x102C, 0x174C, 0x140C, 0x07CB, 0x17C5, 0x1C3B,
			0x18C7, 0x103C, 0x10C8, 0x121C, 0x115C, 0x02CB, 0x19CA, 0x1C80,
			0x1C94, 0x18C7, 0x1C47, 0x1BC3, 0x1CBA, 0x03C0, 0x12CA, 0x1CB6,
			0x1C23, 0x1BC3, 0x1C64, 0x1C01, 0x1C40, 0x0AC1, 0x19C5, 0x1C1A,
			0x11C0, 0x1C90, 0x1C75, 0x13C2, 0x1C37, 0x02CA, 0x1C65, 0x17C4,
			0x1BC7, 0x1B6C, 0x151C, 0x18C3, 0x113C, 0x04C8, 0x1C65, 0x17C4,
			0x194C, 0x19C5, 0x126C, 0x180C, 0x102C, 0x08C7, 0x1945, 0x121A,
			0x17B6, 0x0380, 0x1A65, 0x1190, 0x1B23, 0x0784, 0x1B65, 0x1B59,
			0x121A, 0x1380, 0x1794, 0x0B97, 0x1945, 0x17B6, 0x181A, 0x1801,
			0x1A38, 0x0A23, 0x1945, 0x121A, 0x10B6, 0x103B, 0x1680, 0x0678,
			0x1945, 0x11A6, 0x1038, 0x1172, 0x17B2, 0x0167, 0x1A45, 0x17B6,
			0x1380, 0x1429, 0x1219, 0x04A2, 0x1A65, 0x1794, 0x1197, 0x13B2,
			0x1817, 0x0801, 0x1905, 0x121A, 0x1345, 0x17B6, 0x1350, 0x0384,
			0x1065, 0x1590, 0x11A6, 0x1784, 0x1B23, 0x0016, 0x1B65, 0x135A,
			0x1784, 0x1019, 0x1B53, 0x0A23, 0x1A65, 0x1190, 0x1342, 0x1384,
			0x1472, 0x07B2, 0x1A65, 0x1784, 0x10B9, 0x103B, 0x1B29, 0x0219,
			0x1A45, 0x18A6, 0x1190, 0x13B2, 0x14A8, 0x0678, 0x1C65, 0x1C59,
			0x121A, 0x14C9, 0x10C8, 0x1C78, 0x1C47, 0x1C3B, 0x16CB, 0x0C03,
			0x1945, 0x1CA6, 0x13C0, 0x11C2, 0x1CB2, 0x1C3B, 0x1C80, 0x1C78,
			0x17C6, 0x0C1A, 0x1C65, 0x1CA6, 0x19C5, 0x11AC, 0x1C21, 0x1CB2,
			0x17C4, 0x1BC7, 0x1C94, 0x0803, 0x1945, 0x12CA, 0x1CB6, 0x1C3B,
			0x1C23, 0x1C1A, 0x1C01, 0x1C78, 0x10C8, 0x0C67, 0x1C65, 0x1A6C,
			0x17C4, 0x159C, 0x194C, 0x178C, 0x180C, 0x11AC, 0x11C0, 0x03B2,
			0x1945, 0x1CA6, 0x17BC, 0x18C3, 0x1C23, 0x1CB2, 0x1C67, 0x1C01,
			0x1AC1, 0x0C80, 0x1C65, 0x1C5A, 0x1CB6, 0x12CA, 0x17C4, 0x1C7B,
			0x1C19, 0x14C9, 0x1C21, 0x0038, 0x1AC5, 0x1CA6, 0x1C45, 0x17C6,
			0x1C94, 0x1C19, 0x1CB2, 0x11C2, 0x1C7B, 0x0380, 0x1A65, 0x1C3B,
			0x17C4, 0x18C7, 0x180C, 0x103C, 0x1B2C, 0x1C19, 0x121C, 0x094C,
			0x1AC5, 0x1C45, 0x17B6, 0x10C8, 0x14C9, 0x1C19, 0x1C01, 0x1C38,
			0x1C23, 0x02CA, 0x1A65, 0x119C, 0x11C0, 0x13C2, 0x138C, 0x180C,
			0x194C, 0x17BC, 0x17C4, 0x0B2C, 0x1AC5, 0x1A6C, 0x1C19, 0x194C,
			0x145C, 0x167C, 0x180C, 0x18C7, 0x101C, 0x0B23, 0x1C65, 0x16CA,
			0x12CB, 0x159C, 0x121C, 0x11AC, 0x103C, 0x10C9, 0x13BC, 0x0784,
			0x1C45, 0x17C6, 0x1C59, 0x121A, 0x1C84, 0x1C78, 0x1CB6, 0x1C3B,
			0x1C90, 0x03C0, 0x1C65, 0x19C5, 0x121A, 0x1C38, 0x17C4, 0x1BC7,
			0x1C84, 0x1C03, 0x1C90, 0x0CB6, 0x1C45, 0x16CA, 0x10C9, 0x14C8,
			0x159C, 0x101C, 0x11AC, 0x167C, 0x178C, 0x023B, 0x1C65, 0x12CA,
			0x13C2, 0x159C, 0x11C0, 0x11AC, 0x13BC, 0x1B6C, 0x190C, 0x0784,
			0x19C5, 0x12CA, 0x1C45, 0x17B6, 0x1AC1, 0x1C01, 0x1C90, 0x1C84,
			0x1C23, 0x08C3, 0x1A65, 0x14C8, 0x10C9, 0x103C, 0x138C, 0x147C,
			0x17BC, 0x121C, 0x12CB, 0x019C, 0x1AC5, 0x15C4, 0x17B6, 0x1C19,
			0x11C2, 0x13C0, 0x1C90, 0x1CA2, 0x1C84, 0x0C38, 0x1AC5, 0x1B6C,
			0x1C19, 0x1A2C, 0x121C, 0x190C, 0x103C, 0x1BC3, 0x165C, 0x0784,
			0x1AC5, 0x16CA, 0x12CB, 0x145C, 0x167C, 0x17BC, 0x123C, 0x138C,
			0x14C8, 0x0019, 0x1C65, 0x15AC, 0x17C4, 0x17BC, 0x1B6C, 0x1A2C,
			0x138C, 0x13C2, 0x184C, 0x0190, 0x1AC5, 0x1B6C, 0x145C, 0x1C78,
			0x1BC3, 0x167C, 0x184C, 0x1A2C, 0x123C, 0x0019, 0x1C65, 0x1C5A,
			0x1C90, 0x1C03, 0x1C38, 0x1C84, 0x1C47, 0x1C7B, 0x1CB6, 0x1CA2,
			0x1C21, 0x0C19, 0x1AC5, 0x1A6C, 0x138C, 0x123C, 0x1B2C, 0x145C,
			0x17BC, 0x167C, 0x194C, 0x119C, 0x101C, 0x080C, 0x1C65, 0x1CA6,
			0x1CB2, 0x1C59, 0x1C21, 0x1C1A, 0x1C94, 0x1C47, 0x1C78, 0x1C80,
			0x1C03, 0x0C3B, 0x1C45, 0x1B6C, 0x159C, 0x11AC, 0x101C, 0x190C,
			0x184C, 0x178C, 0x167C, 0x13BC, 0x123C, 0x0A2C, 0x1A65, 0x1784,
			0x1B87, 0x18B3, 0x1804, 0x1094, 0x1190, 0x1310, 0x1213, 0x0B23,
			0x1945, 0x115A, 0x17B6, 0x1380, 0x1302, 0x1012, 0x1908, 0x1498,
			0x1951, 0x0A21, 0x1A65, 0x19A5, 0x1A91, 0x1A26, 0x12B6, 0x13B2,
			0x1132, 0x1031, 0x1901, 0x0784, 0x1945, 0x1BA6, 0x1380, 0x1837,
			0x13B7, 0x1230, 0x1120, 0x121A, 0x12AB, 0x067B, 0x1465, 0x1BA6,
			0x1519, 0x121A, 0x12AB, 0x15A1, 0x1594, 0x1476, 0x17B6, 0x0803,
			0x1A65, 0x13B2, 0x18B3, 0x1574, 0x1B87, 0x1B62, 0x16A2, 0x1756,
			0x1847, 0x0190, 0x1465, 0x1459, 0x121A, 0x1380, 0x1089, 0x1849,
			0x1783, 0x1B73, 0x17B6, 0x0764, 0x1A65, 0x1190, 0x1A91, 0x19A5,
			0x1940, 0x1480, 0x1784, 0x1574, 0x1675, 0x03B2, 0x1A65, 0x1380,
			0x1219, 0x1942, 0x14B2, 0x07B4, 0x1A35, 0x1584, 0x17B6, 0x1190,
			0x123A, 0x0385, 0x1965, 0x121A, 0x1B03, 0x1B60, 0x1690, 0x0784,
			0x1945, 0x17A6, 0x13B2, 0x1018, 0x1178, 0x01A7,
		};

		struct GridPoint {
			int X{}, Y{}, Z{};
			[[nodiscard]] GridPoint operator+(GridPoint Other) const {
				return {X + Other.X, Y + Other.Y, Z + Other.Z};
			}
			[[nodiscard]] GridPoint operator-(GridPoint Other) const {
				return {X - Other.X, Y - Other.Y, Z - Other.Z};
			}
		};

		// MC33++ cube indexing travels around the YZ face at X=0,
		// then repeats that order on the X=1 face.
		constexpr std::array<GridPoint, 8> Corners{{
			{0,0,0}, {0,1,0}, {0,1,1}, {0,0,1}, {1,0,0}, {1,1,0}, {1,1,1}, {1,0,1}
		}};
		constexpr std::array<GridPoint, 3> Axes{{{1,0,0}, {0,1,0}, {0,0,1}}};
		struct GridEdge {
			int Lower, Upper;
			std::uint8_t Axis;
		};
		constexpr std::array<GridEdge, 12> Edges{{
			{0,1,1}, {1,2,2}, {3,2,1}, {0,3,2},
			{4,5,1}, {5,6,2}, {7,6,1}, {4,7,2},
			{0,4,0}, {1,5,0}, {2,6,0}, {3,7,0}
		}};
		// Opposing faces in a common axis frame share their first diagonal in ties.
		constexpr std::array<std::array<int, 4>, 6> Faces{{
			{{0,1,5,4}}, {{1,2,6,5}}, {{3,2,6,7}},
			{{0,3,7,4}}, {{0,1,2,3}}, {{4,5,6,7}}
		}};

		[[nodiscard]] constexpr int Bit(int Corner) { return 128 >> Corner; }

		[[nodiscard]] int FaceDiagonal(const std::array<double, 8> &Values, int Face) {
			const auto &[A, B, C, D] = Faces[Face];
			return Values[A] * Values[C] < Values[B] * Values[D]
				? Bit(B) | Bit(D) : Bit(A) | Bit(C);
		}

		[[nodiscard]] std::array<int, 6> TestFaces(const std::array<double, 8> &Values, int Bits) {
			std::array<int, 6> Result{};
			for (int Face = 0; Face != 6; ++Face) {
				const auto &[A, B, C, D] = Faces[Face];
				const int FaceBits = Bits & (Bit(A) | Bit(B) | Bit(C) | Bit(D));
				if (FaceBits == (Bit(A) | Bit(C)) || FaceBits == (Bit(B) | Bit(D)))
					Result[Face] = (FaceBits & FaceDiagonal(Values, Face)) != 0 ? 1 : -1;
			}
			return Result;
		}

		// The stationary point of the bilinear-slice determinant classifies
		// connectivity along one body diagonal. Case 13.5 also selects the end
		// of the diagonal connected to the cube interior.
		[[nodiscard]] int TestInterior(const std::array<double, 8> &Values,
			int Diagonal, bool SelectEnd = false) {
			const auto [A, B, C, D, At, Bt, Ct, Dt] = Values;
			const double Da = At - A, Db = Bt - B, Dc = Ct - C, Dd = Dt - D;
			const double Quadratic = Da * Dc - Db * Dd;
			const bool Odd = Diagonal % 2 != 0;
			if (Quadratic == 0 || (Quadratic > 0) != Odd)
				return 0;
			const double Linear = A * Dc + C * Da - B * Dd - D * Db;
			const double T = -Linear / (2 * Quadratic);
			if (T <= 0 || T >= 1)
				return 0;

			const double SliceA = A + Da * T, SliceB = B + Db * T;
			const double SliceAc = SliceA * (C + Dc * T);
			const double SliceBd = SliceB * (D + Dd * T);
			const double Selected = Odd ? SliceBd : SliceAc;
			const double Alternate = Odd ? SliceAc : SliceBd;
			if (Selected < 0 || Selected <= Alternate)
				return 0;
			const bool SameSign = std::signbit(Odd ? SliceB : SliceA) == std::signbit(Values[Diagonal]);
			return static_cast<int>(SameSign) + static_cast<int>(SelectEnd);
		}

		struct Pattern {
			int Offset;
			bool Reverse;
		};

		// The offsets are part of the v5.4 packed-table format. Each continuation
		// word encodes a triangle as three edge IDs, or ID 12 for a cell vertex.
		[[nodiscard]] Pattern SelectPattern(const std::array<double, 8> &Values, int AirBits) {
			const bool Complemented = (AirBits & 128) != 0;
			const auto Descriptor = Patterns[Complemented ? (AirBits ^ 255) : AirBits];
			const bool Reverse = Complemented != ((Descriptor & 2048) != 0);
			const int TestBits = Reverse ? AirBits : (AirBits ^ 255);
			const int Group = Descriptor >> 12;
			int Variant = Descriptor & 2047;
			int Offset = Variant;
			if (Group == 1) { // MC33 case 3
				Offset = TestBits & FaceDiagonal(Values, Variant / 4) ? 183 + 2 * Variant : 159 + Variant;
			} else if (Group == 2) { // case 4
				Offset = TestInterior(Values, Variant) ? 239 + 6 * Variant : 231 + 2 * Variant;
			} else if (Group == 3) { // case 6
				if (TestBits & FaceDiagonal(Values, Variant % 6))
					Offset = 575 + 5 * Variant;
				else
					Offset = TestInterior(Values, Variant / 6) ? 407 + 7 * Variant : 335 + 3 * Variant;
			} else if (Group >= 4) {
				const auto FaceTests = TestFaces(Values, Group == 7 ? 165 : TestBits);
				const int FaceTotal = std::accumulate(FaceTests.begin(), FaceTests.end(), 0);
				const auto &F = FaceTests;
				switch (Group) {
				case 4: // case 7
					switch (FaceTotal) {
					case -3: Offset = 695 + 3 * Variant; break;
					case -1: Offset = (F[4] + F[5] >= 0 ? 719 : F[0] + F[2] < 0 ? 759 : 799) + 5 * Variant; break;
					case  1: Offset = (F[4] + F[5] < 0 ? 983 : F[0] + F[2] < 0 ? 839 : 911) + 9 * Variant; break;
					default: Offset = TestInterior(Values, Variant / 2) ? 1095 + 9 * Variant : 1055 + 5 * Variant; break;
					}
					break;
				case 5: // case 10
					if (FaceTotal < 0) {
						const bool Connected = TestInterior(Values, 0) ||
							(Variant < 2 && TestInterior(Values, Variant == 0 ? 3 : 1));
						Offset = Connected ? 1213 + 8 * Variant : 1189 + 4 * Variant;
					} else if (FaceTotal > 0) {
						const bool Connected = Variant >= 2 ? TestInterior(Values, 1) != 0
							: TestInterior(Values, 2) || TestInterior(Values, Variant == 0 ? 1 : 3);
						Offset = Connected ? 1237 + 8 * Variant : 1201 + 4 * Variant;
					} else {
						Offset = (F[2 + Variant] < 0 ? 1261 : 1285) + 8 * Variant;
					}
					break;
				case 6: { // case 12
					constexpr std::array<int, 12> NegativeDiagonal{{0,3,0,0,1,0,0,0,2,2,1,3}};
					constexpr std::array<int, 12> PositiveDiagonal{{1,1,2,3,3,1,3,2,3,1,2,2}};
					if (FaceTotal < 0)
						Offset = TestInterior(Values, NegativeDiagonal[Variant]) ? 1453 + 8 * Variant : 1357 + 4 * Variant;
					else if (FaceTotal > 0)
						Offset = TestInterior(Values, PositiveDiagonal[Variant]) ? 1549 + 8 * Variant : 1405 + 4 * Variant;
					else
						Offset = (F[Variant / 2] < 0 ? 1645 : 1741) + 8 * Variant;
					break;
				}
				default: // case 13
					switch (std::abs(FaceTotal)) {
					case 0: {
						Variant = 2 * (F[1] < 0) + (F[5] < 0);
						if (F[0] * F[1] == F[5]) {
							Offset = 2157 + 12 * Variant;
						} else {
							const int Interior = TestInterior(Values, Variant, true);
							Offset = 2285 + (Interior ? 10 * Variant - 40 * Interior : 6 * Variant);
						}
						break;
					}
					case 2: {
						const int A = F[0] < 0 ? (F[2] > 0) : 12 + (F[2] < 0);
						const int B = F[1] < 0 ? (F[3] < 0) : 6 + (F[3] > 0);
						Offset = 1917 + 10 * (A + B) + (F[4] > 0 ? 30 : 0);
						break;
					}
					case 4:
						Variant = 21 + 11 * F[0] + 4 * F[1] + 3 * F[2] + 2 * F[3] + F[4];
						if (Variant >= 16)
							Variant -= Variant >= 32 ? 20 : 10;
						Offset = 1845 + 3 * Variant;
						break;
					default:
						Offset = 1839 + 2 * F[0];
					}
				}
			}
			return {Offset, Reverse};
		}

		struct PrecisePoint {
			double X{}, Y{}, Z{};
			[[nodiscard]] PrecisePoint operator+(PrecisePoint Other) const {
				return {X + Other.X, Y + Other.Y, Z + Other.Z};
			}
			[[nodiscard]] PrecisePoint operator*(double Scale) const {
				return {X * Scale, Y * Scale, Z * Scale};
			}
			[[nodiscard]] SurfacePoint Round() const {
				return {static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z)};
			}
		};

		[[nodiscard]] double Dot(PrecisePoint A, PrecisePoint B) {
			return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
		}

		[[nodiscard]] SurfacePoint Normal(PrecisePoint Gradient, SurfacePoint Fallback) {
			const double LengthSquared = Dot(Gradient, Gradient);
			return LengthSquared > 0 ? (Gradient * (1 / std::sqrt(LengthSquared))).Round() : Fallback;
		}

		template<typename Real>
		[[nodiscard]] std::array<Real, 3> Cross(SurfacePoint A, SurfacePoint B, SurfacePoint C) {
			const Real Ux = static_cast<Real>(B.X) - A.X, Uy = static_cast<Real>(B.Y) - A.Y;
			const Real Uz = static_cast<Real>(B.Z) - A.Z;
			const Real Vx = static_cast<Real>(C.X) - A.X, Vy = static_cast<Real>(C.Y) - A.Y;
			const Real Vz = static_cast<Real>(C.Z) - A.Z;
			return {Uy * Vz - Uz * Vy, Uz * Vx - Ux * Vz, Ux * Vy - Uy * Vx};
		}

		[[nodiscard]] bool ValidSpacing(double Spacing) {
			return Spacing == GridSpec{-1}.GetSpacing() || Spacing == GridSpec{0}.GetSpacing() ||
				Spacing == GridSpec{1}.GetSpacing();
		}

		[[nodiscard]] double Density(Sample Value) {
			// An exact zero is air. Bias it by half of one code so distinct
			// lattice edges cannot manufacture coincident vertices at a corner.
			return Value.Density == 0 ? 0.5 : Value.Density;
		}

		template<typename T>
		void ReserveBounded(std::vector<T> &Values, std::size_t Added, std::size_t Limit) {
			const auto Needed = Values.size() + Added;
			if (Needed > Values.capacity())
				Values.reserve(std::min(Limit, std::max(Needed, Values.capacity() * 2)));
		}

		// One bit per owned X cell. Only a row of mixed-sign cells needs the
		// eight corner values for MC33. Halo samples still supply gradients.
		struct CellRow {
			std::uint64_t AnySolid;
			std::uint64_t AllSolid;
		};

		[[nodiscard]] CellRow GetCellRow(const SurfaceInput &Input, std::uint32_t Y, std::uint32_t Z) {
			static_assert(MaximumSide <= std::numeric_limits<std::uint64_t>::digits);
			const auto Width = Input.CellsX;
			const auto Offset = ((Z + 1) * (Input.CellsY + 3) + Y + 1) * (Width + 3) + 1;
			const auto *Samples = Input.Samples.data() + Offset;
			std::uint64_t Left = 0;
			for (std::uint32_t X = 0; X < Width; ++X)
				Left |= std::uint64_t(Samples[X].Density < 0) << X;
			// The right endpoint of the last cell can be sample 64. Insert it
			// after shifting so the shift count never exceeds 63.
			const auto Right = (Left >> 1) | (std::uint64_t(Samples[Width].Density < 0) << (Width - 1));
			return {Left | Right, Left & Right};
		}

		[[nodiscard]] std::uint64_t CrossingCells(CellRow A, CellRow B, CellRow C, CellRow D) {
			return (A.AnySolid | B.AnySolid | C.AnySolid | D.AnySolid) &
				~(A.AllSolid & B.AllSolid & C.AllSolid & D.AllSolid);
		}

		struct Extraction {
			const SurfaceInput &Input;
			const SurfaceLimits &Limits;
			SurfaceMesh &Mesh;
			std::vector<std::uint32_t> EdgeVertices;

			[[nodiscard]] std::uint32_t SampleIndex(GridPoint Point) const {
				return ((Point.Z + 1) * (Input.CellsY + 3) + (Point.Y + 1)) *
					(Input.CellsX + 3) + Point.X + 1;
			}

			[[nodiscard]] double Get(GridPoint Point) const {
				return Density(Input.Samples[SampleIndex(Point)]);
			}

			[[nodiscard]] PrecisePoint Gradient(GridPoint Point) const {
				return {Get(Point + Axes[0]) - Get(Point - Axes[0]),
					Get(Point + Axes[1]) - Get(Point - Axes[1]),
					Get(Point + Axes[2]) - Get(Point - Axes[2])};
			}

			[[nodiscard]] std::uint32_t AddVertex(SurfaceVertex Vertex) {
				if (Mesh.Vertices.size() >= Limits.MaxVertices)
					return MissingIndex;
				const auto Id = static_cast<std::uint32_t>(Mesh.Vertices.size());
				ReserveBounded(Mesh.Vertices, 1, Limits.MaxVertices);
				Mesh.Vertices.push_back(Vertex);
				return Id;
			}

			[[nodiscard]] std::uint32_t GetEdge(GridPoint Cell, int Id) {
				const auto [Lower, Upper, Axis] = Edges[Id];
				const auto A = Cell + Corners[Lower], B = Cell + Corners[Upper];
				const auto EdgeIndex = ((A.Z * (Input.CellsY + 1) + A.Y) * (Input.CellsX + 1) + A.X) * 3 + Axis;
				auto &Result = EdgeVertices[EdgeIndex];
				if (Result != MissingIndex)
					return Result;

				const double Va = Get(A), Vb = Get(B);
				const double T = Va / (Va - Vb);
				const auto AlongEdge = Axes[Axis];
				const PrecisePoint Position{A.X + AlongEdge.X * T, A.Y + AlongEdge.Y * T, A.Z + AlongEdge.Z * T};
				const auto GradientValue = Gradient(A) * (1 - T) + Gradient(B) * T;
				// The outward edge direction is a deterministic fallback at a critical point.
				const double Direction = Va < 0 ? 1 : -1;
				const auto Fallback = (PrecisePoint{double(AlongEdge.X), double(AlongEdge.Y), double(AlongEdge.Z)}
					* Direction).Round();
				const auto SolidIndex = SampleIndex(Va < 0 ? A : B);
				const auto Start = static_cast<std::uint8_t>(A.X * AlongEdge.X + A.Y * AlongEdge.Y + A.Z * AlongEdge.Z);
				Result = AddVertex({(Position * Input.Spacing).Round(), Normal(GradientValue, Fallback),
					Input.Samples[SolidIndex].Material, SolidIndex, Start, Axis});
				return Result;
			}

			[[nodiscard]] std::uint32_t AddInterior(GridPoint Cell, const std::array<double, 8> &Values) {
				PrecisePoint GradientValue{};
				for (const auto Corner : Corners)
					GradientValue = GradientValue + Gradient(Cell + Corner);
				// Material provenance is stable even when the center has no useful scalar gradient.
				const auto Chosen = static_cast<std::size_t>(
					std::max_element(Values.begin(), Values.end()) - Values.begin());
				const auto SolidIndex = SampleIndex(Cell + Corners[Chosen]);
				const PrecisePoint Center{Cell.X + 0.5, Cell.Y + 0.5, Cell.Z + 0.5};
				return AddVertex({(Center * Input.Spacing).Round(), Normal(GradientValue, {0, 1, 0}),
					Input.Samples[SolidIndex].Material, SolidIndex});
			}

			[[nodiscard]] SurfaceStatus ExtractCell(GridPoint Cell) {
				std::array<double, 8> Values{};
				int AirBits = 0;
				for (int Id = 0; Id != 8; ++Id) {
					Values[Id] = -Get(Cell + Corners[Id]);
					if (Values[Id] < 0)
						AirBits |= Bit(Id);
				}
				if (AirBits == 0 || AirBits == 255)
					return SurfaceStatus::Success;
				const auto [Offset, Reverse] = SelectPattern(Values, AirBits);
				auto Center = MissingIndex;
				for (int Word = Offset + 1; Word < static_cast<int>(Patterns.size()) && Word <= Offset + 12; ++Word) {
					const auto Encoded = Patterns[Word];
					std::array<std::uint32_t, 3> Triangle{};
					for (int Corner = 0; Corner != 3; ++Corner) {
						const int Id = (Encoded >> (8 - 4 * Corner)) & 15;
						if (Id > 12)
							return SurfaceStatus::Degenerate;
						if (Id == 12 && Center == MissingIndex)
							Center = AddInterior(Cell, Values);
						Triangle[Corner] = Id == 12 ? Center : GetEdge(Cell, Id);
						if (Triangle[Corner] == MissingIndex)
							return SurfaceStatus::WorkLimit;
					}
					if (Reverse)
						std::swap(Triangle[0], Triangle[1]);
					const auto [A, B, C] = Triangle;
					const auto CrossValue = Cross<double>(Mesh.Vertices[A].Position, Mesh.Vertices[B].Position,
						Mesh.Vertices[C].Position);
					if (CrossValue[0] == 0 && CrossValue[1] == 0 && CrossValue[2] == 0)
						return SurfaceStatus::Degenerate;
					if (Mesh.Indices.size() + 3 > Limits.MaxIndices)
						return SurfaceStatus::WorkLimit;
					ReserveBounded(Mesh.Indices, 3, Limits.MaxIndices);
					Mesh.Indices.insert(Mesh.Indices.end(), Triangle.begin(), Triangle.end());
					if ((Encoded & 0xF000) == 0)
						return SurfaceStatus::Success;
				}
				return SurfaceStatus::Degenerate;
			}
		};

		[[nodiscard]] bool Finite(SurfacePoint Point) {
			return std::isfinite(Point.X) && std::isfinite(Point.Y) && std::isfinite(Point.Z);
		}

		[[nodiscard]] MaterialId TriangleMaterial(MaterialId A, MaterialId B, MaterialId C) {
			if (A == B || A == C)
				return A;
			return B == C ? B : std::min({A, B, C});
		}
	}

	SurfaceStatus ExtractSurface(const SurfaceInput &Input, const SurfaceLimits &Limits,
		SurfaceMesh &Output, std::stop_token Stop) {
		if (Input.CellsX == 0 || Input.CellsY == 0 || Input.CellsZ == 0 ||
			Input.CellsX > MaximumSide || Input.CellsY > MaximumSide || Input.CellsZ > MaximumSide ||
			!ValidSpacing(Input.Spacing) ||
			Input.Samples.size() != (Input.CellsX + 3) * (Input.CellsY + 3) * (Input.CellsZ + 3))
			return SurfaceStatus::InvalidInput;
		if (Input.CellsX * Input.CellsY * Input.CellsZ > Limits.MaxCells ||
			Limits.MaxVertices > MaximumVertexCount || Limits.MaxIndices > MaximumIndexCount)
			return SurfaceStatus::WorkLimit;
		if (Stop.stop_requested())
			return SurfaceStatus::Canceled;

		bool AnySolid = false, AnyAir = false;
		for (const auto Value : Input.Samples) {
			if (!IsValid(Value))
				return SurfaceStatus::InvalidInput;
			AnySolid |= Value.Density < 0;
			AnyAir |= Value.Density >= 0;
		}

		SurfaceMesh Candidate;
		Candidate.Spacing = Input.Spacing;
		if (AnySolid && AnyAir) {
			try {
				const auto EdgeCount = 3 * (Input.CellsX + 1) * (Input.CellsY + 1) * (Input.CellsZ + 1);
				Extraction State{Input, Limits, Candidate, {}};
				std::array<CellRow, MaximumSide + 1> Front;
				for (std::uint32_t Y = 0; Y <= Input.CellsY; ++Y)
					Front[Y] = GetCellRow(Input, Y, 0);
				for (std::uint32_t Z = 0; Z < Input.CellsZ; ++Z) {
					auto Low = GetCellRow(Input, 0, Z + 1);
					for (std::uint32_t Y = 0; Y < Input.CellsY; ++Y) {
						if (Stop.stop_requested())
							return SurfaceStatus::Canceled;
						const auto High = GetCellRow(Input, Y + 1, Z + 1);
						auto Cells = CrossingCells(Front[Y], Front[Y + 1], Low, High);
						Front[Y] = Low;
						Low = High;
						if (Cells && State.EdgeVertices.empty())
							State.EdgeVertices.assign(EdgeCount, MissingIndex);
						for (; Cells; Cells &= Cells - 1) {
							const auto X = std::countr_zero(Cells);
							const auto Status = State.ExtractCell({X, static_cast<int>(Y), static_cast<int>(Z)});
							if (Status != SurfaceStatus::Success)
								return Status;
						}
					}
					Front[Input.CellsY] = Low;
				}
				if (Input.CaptureMaterials && !Candidate.Vertices.empty()) {
					Candidate.MaterialExtent = {Input.CellsX+3,Input.CellsY+3,Input.CellsZ+3};
					Candidate.MaterialField.reserve(Input.Samples.size());
					for (const auto Value:Input.Samples) Candidate.MaterialField.push_back(Value.Material);
				}
			} catch (const std::bad_alloc &) {
				return SurfaceStatus::AllocationFailure;
			}
		}
		if (Stop.stop_requested())
			return SurfaceStatus::Canceled;
		Output = std::move(Candidate);
		return SurfaceStatus::Success;
	}

	SurfaceStatus CompactSurfaceMaterialField(SurfaceMesh &Mesh) {
		if(!IsTerrainMaterialFieldMode(Mesh.MaterialMode))return SurfaceStatus::InvalidInput;
		if((Mesh.MaterialMode==TerrainMaterialFieldMode::SurfaceLayersTransitionV1)!=bool(Mesh.MaterialTransitions)||
			(Mesh.MaterialTransitions&&!IsSurfaceMaterialTransitionsValid(*Mesh.MaterialTransitions,Mesh.Spacing)))return SurfaceStatus::InvalidInput;
		if(IsSurfaceMaterialField(Mesh.MaterialMode)&&
			!IsTerrainMaterialFieldShape(Mesh.MaterialMode,Mesh.MaterialExtent[0],Mesh.MaterialExtent[1],Mesh.MaterialExtent[2],GetSurfaceMaterialFieldSize(Mesh)))return SurfaceStatus::InvalidInput;
		if(Mesh.SharedMaterialField)return Mesh.MaterialField.empty()&&Mesh.SharedMaterialField->IsValid()?SurfaceStatus::Success:SurfaceStatus::InvalidInput;
		if(Mesh.MaterialField.empty())return SurfaceStatus::Success;
		const auto &E=Mesh.MaterialExtent;
		if(!IsTerrainMaterialFieldShape(Mesh.MaterialMode,E[0],E[1],E[2],Mesh.MaterialField.size()))return SurfaceStatus::InvalidInput;
		try {
			auto Field=std::make_shared<SurfaceMaterialField>();
			Field->Indices.reserve(Mesh.MaterialField.size());
			Field->Palette.reserve(std::min<std::size_t>(256,Mesh.MaterialField.size()));
			std::map<MaterialId,std::uint8_t> Slots;
			for(const auto Id:Mesh.MaterialField){
				auto At=Slots.find(Id);
				if(At==Slots.end()){
					if(Slots.size()==256){
						// Exact fallback shares the old32bit allocation. All throwing
						// preparation is complete before moving the source vector.
						std::vector<std::uint8_t>().swap(Field->Indices);std::vector<MaterialId>().swap(Field->Palette);
						Field->Direct=std::move(Mesh.MaterialField);Mesh.SharedMaterialField=std::move(Field);return SurfaceStatus::Success;
					}
					const auto Slot=static_cast<std::uint8_t>(Slots.size());Field->Palette.push_back(Id);At=Slots.emplace(Id,Slot).first;
				}
				Field->Indices.push_back(At->second);
			}
			Mesh.SharedMaterialField=std::move(Field);std::vector<MaterialId>().swap(Mesh.MaterialField);return SurfaceStatus::Success;
		}catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
	}

	SurfaceStatus RefreshSurfaceMaterials(std::span<const Sample> Samples, SurfaceMesh &Mesh) {
		// This operation consumes a volumetric density/material sample frame.
		// SurfaceLayersV1 needs its separately declared top-ID input contract.
		if(Mesh.MaterialMode!=TerrainMaterialFieldMode::VolumeV1)return SurfaceStatus::InvalidInput;
		if(Mesh.SharedMaterialField&&(!Mesh.MaterialField.empty()||!Mesh.SharedMaterialField->IsValid()))return SurfaceStatus::InvalidInput;
		const auto FieldSize=GetSurfaceMaterialFieldSize(Mesh);
		if (FieldSize) {
			if(FieldSize!=Samples.size()) return SurfaceStatus::InvalidInput;
			for (const auto Value:Samples) if(!IsValid(Value)) return SurfaceStatus::InvalidInput;
		}
		for (const auto &Vertex : Mesh.Vertices) {
			if (Vertex.MaterialSample >= Samples.size())
				return SurfaceStatus::InvalidInput;
			const auto Value = Samples[Vertex.MaterialSample];
			if (!IsValid(Value) || Value.Density >= 0)
				return SurfaceStatus::InvalidInput;
		}
		std::shared_ptr<const SurfaceMaterialField> PaintedField;
		if(Mesh.SharedMaterialField){
			try{
				SurfaceMesh Painted;Painted.MaterialExtent=Mesh.MaterialExtent;Painted.MaterialField.reserve(Samples.size());
				for(const auto &Value:Samples)Painted.MaterialField.push_back(Value.Material);
				const auto Status=CompactSurfaceMaterialField(Painted);if(Status!=SurfaceStatus::Success)return Status;
				PaintedField=std::move(Painted.SharedMaterialField);
			}catch(const std::bad_alloc&){return SurfaceStatus::AllocationFailure;}
		}
		for (auto &Vertex : Mesh.Vertices)
			Vertex.Material = Samples[Vertex.MaterialSample].Material;
		if (!Mesh.MaterialField.empty()) for(std::size_t Index=0;Index<Samples.size();++Index)
			Mesh.MaterialField[Index]=Samples[Index].Material;
		if(PaintedField)Mesh.SharedMaterialField=std::move(PaintedField);
		return SurfaceStatus::Success;
	}

	SurfaceStatus BuildCollisionSurface(const SurfaceMesh &Source, const CollisionSurfacePolicy &Policy,
		CollisionSurfaceMesh &Output, std::stop_token Stop) {
		if (!ValidSpacing(Source.Spacing) || !std::isfinite(Policy.MinimumEdgeFraction) ||
			Policy.MinimumEdgeFraction < 0 || Policy.MinimumEdgeFraction > 1.0f / 16.0f ||
			!std::isfinite(Policy.MinimumAreaSquared) || Policy.MinimumAreaSquared <= 0 ||
			Source.Indices.size() % 3 != 0)
			return SurfaceStatus::InvalidInput;
		if (Source.Vertices.size() > MaximumVertexCount || Source.Indices.size() > MaximumIndexCount)
			return SurfaceStatus::WorkLimit;
		if (Stop.stop_requested())
			return SurfaceStatus::Canceled;

		CollisionSurfaceMesh Candidate;
		try {
			Candidate.Positions.reserve(Source.Vertices.size());
			for (const auto &Vertex : Source.Vertices) {
				if (Stop.stop_requested())
					return SurfaceStatus::Canceled;
				if (!Finite(Vertex.Position) || Vertex.Material == 0 || Vertex.EdgeAxis > InteriorAxis ||
					Vertex.EdgeStart >= MaximumSide)
					return SurfaceStatus::InvalidInput;
				auto Position = Vertex.Position;
				if (Vertex.EdgeAxis < InteriorAxis) {
					std::array<float *, 3> Components{&Position.X, &Position.Y, &Position.Z};
					auto &Value = *Components[Vertex.EdgeAxis];
					const double Start = Vertex.EdgeStart;
					const double Fraction = Value / Source.Spacing - Start;
					if (Fraction <= 0 || Fraction >= 1)
						return SurfaceStatus::InvalidInput;
					const double Inset = Policy.MinimumEdgeFraction;
					const auto Adjusted = static_cast<float>((Start + std::clamp(Fraction, Inset, 1 - Inset))
						* Source.Spacing);
					Candidate.MaximumDisplacement = std::max(Candidate.MaximumDisplacement, std::abs(Adjusted - Value));
					Value = Adjusted;
				}
				Candidate.Positions.push_back(Position);
			}
			Candidate.TriangleMaterials.reserve(Source.Indices.size() / 3);
			for (std::size_t Index = 0; Index < Source.Indices.size(); Index += 3) {
				if (Stop.stop_requested())
					return SurfaceStatus::Canceled;
				const auto A = Source.Indices[Index], B = Source.Indices[Index + 1], C = Source.Indices[Index + 2];
				if (A >= Source.Vertices.size() || B >= Source.Vertices.size() || C >= Source.Vertices.size())
					return SurfaceStatus::InvalidInput;
				const auto Area = Cross<float>(Candidate.Positions[A], Candidate.Positions[B], Candidate.Positions[C]);
				const auto Original = Cross<double>(Source.Vertices[A].Position, Source.Vertices[B].Position,
					Source.Vertices[C].Position);
				const float AreaSquared = Area[0] * Area[0] + Area[1] * Area[1] + Area[2] * Area[2];
				const double Direction = Area[0] * Original[0] + Area[1] * Original[1] + Area[2] * Original[2];
				if (!std::isfinite(AreaSquared) || AreaSquared < Policy.MinimumAreaSquared || Direction <= 0)
					return SurfaceStatus::Degenerate;
				Candidate.TriangleMaterials.push_back(TriangleMaterial(
					Source.Vertices[A].Material, Source.Vertices[B].Material, Source.Vertices[C].Material));
			}
			Candidate.Indices = Source.Indices;
		} catch (const std::bad_alloc &) {
			return SurfaceStatus::AllocationFailure;
		}
		if (Stop.stop_requested())
			return SurfaceStatus::Canceled;
		Output = std::move(Candidate);
		return SurfaceStatus::Success;
	}
}
