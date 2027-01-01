// SPDX-License-Identifier: GPL-3.0-or-later
// The Macs that Hackbook has a device tree for. Which of them Setup accepts is in pack.py
struct Kind {
  let board: String  // As in hw.target, without the AP at its end
  let name: String
  let size: Int  // Inches, for the name that GooglebookOS shows
  let soc: String
  let radio: Broadcom?  // The other Macs have Apple's own one, the N1

  var tree: String { "\(board.lowercased()).dtb" }  // In the folder Parts

  static let all = [
    Kind(board: "J813", name: "MacBook Air 13-inch, M5", size: 13, soc: "T8142", radio: nil),
    Kind(board: "J815", name: "MacBook Air 15-inch, M5", size: 15, soc: "T8142", radio: nil),
    Kind(board: "J704", name: "MacBook Pro 14-inch, M5", size: 14, soc: "T8142", radio: Broadcom(chip: 4388, island: "linosa")),
    Kind(board: "J714S", name: "MacBook Pro 14-inch, M5 Pro", size: 14, soc: "T6050S", radio: nil),
    Kind(board: "J714C", name: "MacBook Pro 14-inch, M5 Max", size: 14, soc: "T6050C", radio: nil),
    Kind(board: "J716S", name: "MacBook Pro 16-inch, M5 Pro", size: 16, soc: "T6050S", radio: nil),
    Kind(board: "J716C", name: "MacBook Pro 16-inch, M5 Max", size: 16, soc: "T6050C", radio: nil),
    // Not in pack.py yet. docs/models.md has what is missing
    Kind(board: "J413", name: "MacBook Air 13-inch, M2", size: 13, soc: "T8112", radio: Broadcom(chip: 4387, island: "hokkaido")),
    Kind(board: "J415", name: "MacBook Air 15-inch, M2", size: 15, soc: "T8112", radio: Broadcom(chip: 4387, island: "snake")),
    Kind(board: "J713", name: "MacBook Air 13-inch, M4", size: 13, soc: "T8132", radio: Broadcom(chip: 4388, island: "garden")),
    Kind(board: "J715", name: "MacBook Air 15-inch, M4", size: 15, soc: "T8132", radio: Broadcom(chip: 4388, island: "kos")),
    Kind(board: "J604", name: "MacBook Pro 14-inch, M4", size: 14, soc: "T8132", radio: Broadcom(chip: 4388, island: "guam")),
  ]
}
