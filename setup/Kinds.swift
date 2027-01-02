// SPDX-License-Identifier: GPL-3.0-or-later
// The Macs that Hackbook has a device tree for. setup/pack.py and system/build.sh read this list too, so each Mac keeps its own line
struct Kind {
  enum Radio { case n1, broadcom(String?), other }  // Apple's own; one from Broadcom, with Apple's name for its board where the device tree has it; one without a driver here

  let board: String  // As in hw.target, without the AP at its end
  let name: String
  let size: Int  // Inches, for the name that GooglebookOS shows. 0 for a Mac without a lid
  let soc: String
  let radio: Radio

  init(_ board: String, _ name: String, _ size: Int, _ soc: String, _ radio: Radio) { (self.board, self.name, self.size, self.soc, self.radio) = (board, name, size, soc, radio) }

  var tree: String { "\(board.lowercased()).dtb" }  // In the folder Parts
  var m5: Bool { soc == "T8142" || soc.hasPrefix("T6050") }
  // The firmware comes from the macOS of the startup volume. For M5 the drivers know that of every macOS 27, for the others only that of 27.2. Without this they get the files of 27.2.1, see Apple.swift, which does not have those of the J804
  func own(_ system: String) -> Bool { m5 || board == "J804" || ["27.2", "27.2.1"].contains(system) }
  // The trackpads of the first MacBooks have their program inside, a Mac without a lid has no trackpad
  var trackpad: Bool { size > 0 && !["T8103", "T6000", "T6001"].contains(soc) }

  static let all = [
    Kind("J813", "MacBook Air 13-inch, M5", 13, "T8142", .n1),
    Kind("J815", "MacBook Air 15-inch, M5", 15, "T8142", .n1),
    Kind("J804", "MacBook Pro 14-inch, M6", 14, "T8152", .n1),
    Kind("J873G", "Mac mini, M6", 0, "T8152", .n1),
    Kind("J700", "MacBook Neo 13-inch, A18 Pro", 13, "T8140", .other),
    Kind("J704", "MacBook Pro 14-inch, M5", 14, "T8142", .broadcom("linosa")),
    Kind("J714C", "MacBook Pro 14-inch, M5 Max", 14, "T6050C", .n1),
    Kind("J714S", "MacBook Pro 14-inch, M5 Pro", 14, "T6050S", .n1),
    Kind("J716C", "MacBook Pro 16-inch, M5 Max", 16, "T6050C", .n1),
    Kind("J716S", "MacBook Pro 16-inch, M5 Pro", 16, "T6050S", .n1),
    Kind("J775C", "Mac Studio, M5 Max", 0, "T6050C", .n1),
    Kind("J775D", "Mac Studio, M5 Ultra", 0, "T6050D", .n1),
    Kind("J873S", "Mac mini, M5 Pro", 0, "T6050S", .n1),
    Kind("J713", "MacBook Air 13-inch, M4", 13, "T8132", .broadcom("garden")),
    Kind("J715", "MacBook Air 15-inch, M4", 15, "T8132", .broadcom("kos")),
    Kind("J604", "MacBook Pro 14-inch, M4", 14, "T8132", .broadcom("guam")),
    Kind("J614C", "MacBook Pro 14-inch, M4 Max", 14, "T6041", .broadcom("mriya")),
    Kind("J614S", "MacBook Pro 14-inch, M4 Pro", 14, "T6040", .broadcom("mriya")),
    Kind("J616C", "MacBook Pro 16-inch, M4 Max", 16, "T6041", .broadcom("hostomel")),
    Kind("J616S", "MacBook Pro 16-inch, M4 Pro", 16, "T6040", .broadcom("hostomel")),
    Kind("J575C", "Mac Studio, M4 Max", 0, "T6041", .broadcom("aruba")),
    Kind("J773G", "Mac mini, M4", 0, "T8132", .broadcom("sakhalin")),
    Kind("J773S", "Mac mini, M4 Pro", 0, "T6040", .broadcom("sakhalin")),
    Kind("J623", "iMac 24-inch, M4, 2 ports", 0, "T8132", .broadcom(nil)),
    Kind("J624", "iMac 24-inch, M4, 4 ports", 0, "T8132", .broadcom(nil)),
    Kind("J613", "MacBook Air 13-inch, M3", 13, "T8122", .broadcom("dnieper")),
    Kind("J615", "MacBook Air 15-inch, M3", 15, "T8122", .broadcom("tuzla")),
    Kind("J504", "MacBook Pro 14-inch, M3", 14, "T8122", .broadcom("tresco")),
    Kind("J514M", "MacBook Pro 14-inch, M3 Max (14-core)", 14, "T6034", .broadcom("texa")),
    Kind("J514C", "MacBook Pro 14-inch, M3 Max (16-core)", 14, "T6031", .broadcom("texa")),
    Kind("J514S", "MacBook Pro 14-inch, M3 Pro", 14, "T6030", .broadcom("texa")),
    Kind("J516M", "MacBook Pro 16-inch, M3 Max (14-core)", 16, "T6034", .broadcom("jura")),
    Kind("J516C", "MacBook Pro 16-inch, M3 Max (16-core)", 16, "T6031", .broadcom("jura")),
    Kind("J516S", "MacBook Pro 16-inch, M3 Pro", 16, "T6030", .broadcom("jura")),
    Kind("J575D", "Mac Studio, M3 Ultra", 0, "T6032", .broadcom("aruba")),
    Kind("J433", "iMac 24-inch, M3, 2 ports", 0, "T8122", .broadcom("azores")),
    Kind("J434", "iMac 24-inch, M3, 4 ports", 0, "T8122", .broadcom("iona")),
    Kind("J413", "MacBook Air 13-inch, M2", 13, "T8112", .broadcom("hokkaido")),
    Kind("J415", "MacBook Air 15-inch, M2", 15, "T8112", .broadcom("snake")),
    Kind("J493", "MacBook Pro 13-inch, M2", 13, "T8112", .broadcom("kyushu")),
    Kind("J414C", "MacBook Pro 14-inch, M2 Max", 14, "T6021", .broadcom("tokara")),
    Kind("J414S", "MacBook Pro 14-inch, M2 Pro", 14, "T6020", .broadcom("tokara")),
    Kind("J416C", "MacBook Pro 16-inch, M2 Max", 16, "T6021", .broadcom("amami")),
    Kind("J416S", "MacBook Pro 16-inch, M2 Pro", 16, "T6020", .broadcom("amami")),
    Kind("J180D", "Mac Pro, M2 Ultra", 0, "T6022", .broadcom("sumatra")),
    Kind("J475C", "Mac Studio, M2 Max", 0, "T6021", .broadcom("canary")),
    Kind("J475D", "Mac Studio, M2 Ultra", 0, "T6022", .broadcom("canary")),
    Kind("J473", "Mac mini, M2", 0, "T8112", .broadcom("miyake")),
    Kind("J474S", "Mac mini, M2 Pro", 0, "T6020", .broadcom("tasmania")),
    Kind("J313", "MacBook Air 13-inch, M1", 13, "T8103", .broadcom("shikoku")),
    Kind("J293", "MacBook Pro 13-inch, M1", 13, "T8103", .broadcom("honshu")),
    Kind("J314C", "MacBook Pro 14-inch, M1 Max", 14, "T6001", .broadcom("maldives")),
    Kind("J314S", "MacBook Pro 14-inch, M1 Pro", 14, "T6000", .broadcom("maldives")),
    Kind("J316C", "MacBook Pro 16-inch, M1 Max", 16, "T6001", .broadcom("madagascar")),
    Kind("J316S", "MacBook Pro 16-inch, M1 Pro", 16, "T6000", .broadcom("madagascar")),
    Kind("J375C", "Mac Studio, M1 Max", 0, "T6001", .broadcom("okinawa")),
    Kind("J375D", "Mac Studio, M1 Ultra", 0, "T6002", .broadcom("okinawa")),
    Kind("J274", "Mac mini, M1", 0, "T8103", .broadcom("atlantisb")),
    Kind("J457", "iMac 24-inch, M1, 2 ports", 0, "T8103", .broadcom("santorini")),
    Kind("J456", "iMac 24-inch, M1, 4 ports", 0, "T8103", .broadcom("capri")),
  ]
}
