CM108 TS3 GPIO PTT — โครงการซอร์สโค้ดสำหรับ Windows
=====================================================

นี่คือ “ซอร์สโค้ด” ของปลั๊กอิน TeamSpeak 3 Client ไม่ใช่ DLL ที่คอมไพล์แล้ว
และยังไม่ควรถือว่าได้รับการคอมไพล์หรือทดสอบกับบอร์ด/ไคลเอนต์จริงแล้ว การตรวจสอบ
และ validation กับอุปกรณ์จริงเป็นหน้าที่ของผู้ใช้งาน

วัตถุประสงค์
------------
เมื่อผู้ใช้ TeamSpeak คนอื่น (ไม่ใช่ตัวเอง) พูดอยู่ใน channel ID ที่กำหนด
ปลั๊กอินจะพยายามสั่ง CM108 GPIO หนึ่งขาเพื่อ key PTT ของวิทยุ และจะปล่อย PTT
หลังทุกคนหยุดพูด โดยไม่ทำ channel switching โค้ดนี้ไม่ส่งหรือประมวลผลเสียง
และ callback ของ TeamSpeak เป็นเพียง speech event ไม่ใช่การรับประกันสัญญาณเสียง
หรือการทำงานของฮาร์ดแวร์ PTT

ข้อควรระวังทางไฟฟ้า — อ่านก่อนต่อวิทยุ
---------------------------------------
* ห้ามต่อ GPIO ของ CM108 เข้ากับขาไมโครโฟนหรือขา PTT ของวิทยุโดยตรง
* ต้องต่อผ่านวงจรอินเทอร์เฟซที่เหมาะสมและแยกวงจร เช่น transistor ที่ออกแบบถูกต้อง
  หรือ optocoupler/isolated PTT interface พร้อมตรวจสอบแรงดันและกระแสจริง
* ผู้ใช้ต้องตรวจสอบว่าบอร์ด CM108 ที่ใช้งาน “นำ GPIO ที่เลือกออกมาจริง” และ
  ระดับไฟ/วงจรของบอร์ดตรงกับการใช้งาน
* ทดสอบกับ dummy load และระบบที่ได้รับอนุญาตเท่านั้น ปฏิบัติตามกฎวิทยุและ
  สิทธิ์การใช้งานคลื่นของพื้นที่นั้น

ข้อจำกัดที่ทราบ (สำคัญ)
------------------------
1. เอกสาร CM108 ที่แนบมาไม่ระบุ USB report ID และไม่ให้ค่า VID/PID ตัวเลขคงที่
   โค้ดจึงไม่อ้างว่า report ID หรือ VID/PID ใดเป็นค่าของ CM108 ทุกบอร์ด
2. ค่า report ID เริ่มต้นเป็น 0 และใช้ leading report-ID byte ตาม convention ที่มัก
   พบใน Windows HID API เท่านั้น เป็น assumption ที่ปรับได้ ไม่ใช่ค่าที่ datasheet
   ยืนยันไว้ หาก descriptor/บอร์ดจริงใช้รูปแบบอื่น ต้องแก้ค่าคงที่และวิธีสร้าง buffer
3. อุปกรณ์ HID ของ Windows และบอร์ด CM108 แต่ละรุ่นอาจเปิดเผย report length,
   report method, GPIO และ VID/PID ต่างกัน ต้องตรวจสอบ descriptor และบอร์ดจริง
4. TeamSpeak callback ให้เหตุการณ์เริ่ม/หยุดพูด ไม่ใช่ audio/PTT hardware guarantee
   ต้องตรวจสอบความเข้ากันได้ของ TS3 Client, SDK และอุปกรณ์จริงก่อนใช้งาน
5. โปรเจกต์นี้ไม่มี GUI ตั้งค่าในปลั๊กอิน ค่า configuration เป็น compile-time constants
   และการเขียนค่า register จะส่ง OR0..OR3 ทั้งชุด โดยตั้งเฉพาะ GPIO ที่เลือกเป็น output
   ส่วน GPIO อื่นใน low nibble จะถูกกำหนดตามค่าที่โค้ดส่งออกไป

ข้อเท็จจริงจากเอกสาร CM108 ที่โค้ดใช้
--------------------------------------
* generic HID ใช้สำหรับเข้าถึง register; output report ใช้เขียนได้ 4 bytes
* HID_OR0[7:6] = 00 เลือก GPO
* HID_OR2[3:0] กำหนดทิศทาง GPIO4..GPIO1 โดย 1 = output
* HID_OR1[3:0] กำหนดระดับ output โดย 0 = ขับ low และ 1 = ขับ high
* datasheet ระบุ report descriptor length 48 bytes และ interrupt-IN endpoint 3
  ที่มี maximum packet size 4 bytes แต่ไม่ได้ยืนยันค่า USB report ID

การตั้งค่า (ค่า default เป็นตัวอย่างที่สร้างขึ้น)
-------------------------------------------------
เปิด `cm108_ts3_ptt.c` หรือส่งค่าเป็น CMake cache definitions:

* `CM108_VID` — VID ของบอร์ดจริง (hex) ค่า default `0x0000` เป็น placeholder
* `CM108_PID` — PID ของบอร์ดจริง (hex) ค่า default `0x0000` เป็น placeholder
* `CM108_GPIO_NUMBER` — เลือก GPIO 1..4; default คือ GPIO3
* `CM108_ASSERTED_HIGH` — `1` ให้ระดับ high เป็น asserted, `0` ให้ low เป็น asserted
* `CM108_TARGET_CHANNEL_ID` — TeamSpeak channel ID เป้าหมาย ต้องไม่เป็นศูนย์
* `CM108_REPORT_ID` — default 0 เป็น Windows HID convention/assumption ที่ปรับได้
* `CM108_REPORT_BUFFER_INCLUDES_ID` — default 1 คือ buffer มี byte report ID นำหน้า
* `PTT_TX_DELAY_MS` — หน่วงก่อนเปิด PTT หลังเริ่มมีผู้พูด; default 0 ms (ปิดการหน่วง)
* `PTT_HANG_MS` — default 300 ms เป็น software transmit hang time/หน่วงก่อนปล่อย PTT
* `PTT_WATCHDOG_MS` — default 120000 ms (120 วินาที) เป็น maximum continuous PTT

GPIO3, asserted high, TX Delay 0 ms, hang 300 ms และ watchdog 120 วินาทีเป็นค่า default/illustrative
ที่ผู้จัดทำโครงการเลือกขึ้น ไม่ใช่ค่าที่ผู้ใช้ให้มาและไม่ใช่ค่าที่ datasheet ระบุ

ต้องตั้ง `CM108_TARGET_CHANNEL_ID` เป็น nonzero ก่อนจึงจะ key PTT ได้ เพื่อป้องกัน
การส่งโดยไม่ตั้งใจในทุก channel ตัวอย่าง macro ใน source:

    #define CM108_VID 0x1234u
    #define CM108_PID 0x5678u
    #define CM108_GPIO_NUMBER 1u
    #define CM108_ASSERTED_HIGH 1
    #define CM108_TARGET_CHANNEL_ID 42ULL

การทำงานเพื่อความปลอดภัย
--------------------------
* ไม่ประมวลผลเสียง/ไม่สลับ channel
* ไม่ key จาก client ของตัวเอง
* ไม่ key จาก whisper
* ตรวจสอบ channel ของ client ที่กำลังพูด และ worker จะตรวจซ้ำเพื่อเอา client
  ที่ย้ายออกจาก target channel ออกจากรายการ
* รองรับผู้พูดระยะไกลหลายคนพร้อมกัน; PTT จะปล่อยเมื่อไม่มีผู้พูดเหลือและพ้น
  hang time ประมาณ 300 ms
* เมื่อครบ watchdog 120 วินาที PTT จะถูกปล่อยและไม่ re-arm จนกว่า talker ทั้งหมด
  จะหยุดก่อน
* ตอน init และ shutdown โค้ดพยายาม force ระดับ PTT เป็น released; หากไม่มี HID
  หรือการเขียนล้มเหลว ผู้ใช้ต้องถือว่าสถานะฮาร์ดแวร์ยังไม่ยืนยันและต้องมีวงจร
  fail-safe ภายนอก

การ build ด้วย 64-bit MSVC และ official TS3 Client Plugin SDK
--------------------------------------------------------------
ใช้ Developer Command Prompt/PowerShell ของ Visual Studio ที่มี MSVC x64:

    cmake -S . -B build -A x64 -DTS3_SDK_DIR="C:\path\to\official\ts3-client-sdk"
    cmake --build build --config Release

SDK directory ต้องมี `include\ts3plugin.h` และควรเป็น official Client Plugin SDK
ที่ตรงกับ TeamSpeak 3 Client API version 26 โปรเจกต์นี้ตั้ง `ts3plugin_apiVersion()`
เป็น 26 และใช้ callback `ts3plugin_onTalkStatusChangeEvent` ตามรูปแบบ API ทั่วไป
ของ SDK v26 ไม่ได้เพิ่ม callback ที่ไม่จำเป็นหรือไม่ยืนยันจาก SDK

สามารถ override ค่าหลักผ่าน CMake ได้ เช่น:

    cmake -S . -B build -A x64 ^
      -DTS3_SDK_DIR="C:\path\to\sdk" ^
      -DCM108_VID=0x1234 -DCM108_PID=0x5678 ^
      -DCM108_GPIO_NUMBER=1 -DCM108_ASSERTED_HIGH=1 ^
      -DCM108_TARGET_CHANNEL_ID=42ULL

ใน PowerShell ให้ใช้ backtick แทน `^` หรือเขียนเป็นบรรทัดเดียว ไฟล์ที่ได้โดยทั่วไป
จะอยู่ที่ `build\Release\cm108_ts3_ptt.dll` เมื่อใช้ generator ของ Visual Studio

การติดตั้งและตรวจสอบ
---------------------
1. ปิด TeamSpeak 3 Client ก่อนติดตั้ง และเลือก DLL 64-bit ให้ตรงกับ client 64-bit
2. คัดลอก `cm108_ts3_ptt.dll` ไปยังโฟลเดอร์ปลั๊กอินของ TS3 Client เช่น
   `%APPDATA%\TS3Client\plugins` ตามรูปแบบการติดตั้งของ client
3. เปิด client ไปที่ Tools/Options/Addons/Plugins ตรวจว่าปลั๊กอินโหลดได้ หากไม่โหลด
   ให้ตรวจ architecture, SDK/client compatibility และ dependencies ของ Windows
4. ตรวจ VID/PID จาก Device Manager หรือ USB/HID inspection tool ของอุปกรณ์จริง
   ห้ามเดาจากชื่อ “CM108” เพียงอย่างเดียว
5. ตรวจว่า board เปิดเผย HID output report และ GPIO ที่เลือกจริง รวมทั้งตรวจ
   `OutputReportByteLength` ใน descriptor; โค้ดจะส่ง CM108 output bytes OR0..OR3
   และใช้ `HidD_SetOutputReport` ถ้ารูปแบบจริงไม่ตรง ให้ปรับ
   `CM108_REPORT_BUFFER_INCLUDES_ID`, `CM108_REPORT_ID` และส่วนสร้าง report ให้ตรง
   กับ descriptor ของบอร์ดนั้น โดยไม่ถือว่า report ID 0 เป็นข้อมูลจาก datasheet
6. ตั้ง channel ID ที่ถูกต้องและทดสอบ GPIO กับวงจรแยก/LED หรือ test fixture ก่อน
   ต่อเข้าระบบวิทยุจริง จากนั้นทดสอบกับ dummy load และ authorized system โดยมี
   ผู้ดูแลเฝ้าดู PTT และทางตัดไฟ/ปล่อย PTT ที่ปลอดภัย

การ validate ที่ต้องทำเอง
--------------------------
ซอร์สนี้ไม่ได้อ้างว่า compile/test สำเร็จในสภาพแวดล้อมของผู้ใช้ ต้องตรวจ compile
ด้วย official SDK headers จริง, โหลดบน TS3 Client รุ่นจริง, ตรวจ Windows HID descriptor,
ลองพูดหลาย client พร้อมกัน, ทดสอบ whisper/ย้าย channel, ทดสอบการตัด HID และทดสอบ
watchdog/hang time ก่อนอนุญาตให้ส่ง RF


การปรับรุ่นตามคำขอ: โหมด B และ GPIO3
------------------------------------
รุ่นที่จัดเตรียมนี้กำหนดให้ทำงานเฉพาะ TeamSpeak Channel ID ที่ระบุเท่านั้น
ไม่ทำงานทุกห้อง (Mode B) และตั้งค่า GPIO3 เป็นขาควบคุม PTT

ค่าตั้งต้น USB:
* VID = 0x0D8C
* PID ที่ค้นหา = 0x0008 ถึง 0x000F
* GPIO = 3
* Hang time = 300 ms
* Watchdog = 120 วินาที

ก่อน Build ต้องแก้ `CM108_TARGET_CHANNEL_ID` ใน source หรือส่งค่าเป็น CMake:
`-DCM108_TARGET_CHANNEL_ID=42ULL` (เปลี่ยน 42 เป็น Channel ID จริง)

ข้อควรทราบ:
* PID 0x0008–0x000F เป็นช่วงที่ระบุในโค้ดที่ผู้ใช้ส่งมา ไม่ใช่การยืนยันว่า
  บอร์ด CM108 ทุกตัวใช้ PID ในช่วงนี้
* ต้องตรวจ VID/PID ของอุปกรณ์จริงจาก Device Manager ก่อนใช้งาน
* ยังต้องใช้ Official TeamSpeak 3 Client Plugin SDK ที่มี `include/ts3plugin.h`
  และ compiler สำหรับ Windows x64
* ต้องตรวจ HID output report descriptor ของบอร์ดจริงก่อนต่อวงจร PTT


การตั้งค่าหน่วงรับ-ส่ง (เพิ่มในรุ่นนี้)
----------------------------------------
* `PTT_TX_DELAY_MS` คือเวลารอก่อนเปิด PTT เมื่อมีผู้พูดในห้องเป้าหมาย
  ค่าเริ่มต้น 0 ms; ตั้งเป็น 100 หรือ 200 ms ได้ตามการทดสอบระบบจริง
* `PTT_HANG_MS` คือเวลาคง PTT หลังผู้พูดทุกคนหยุดพูด ค่าเริ่มต้น 300 ms
* ตัวอย่าง CMake: `-DPTT_TX_DELAY_MS=150 -DPTT_HANG_MS=500`
* หากผู้พูดหยุดก่อนครบ TX Delay ระบบจะไม่เปิด PTT; หากมีผู้พูดคนอื่นต่อเนื่อง
  จะนับรวมเป็นการส่งต่อเนื่อง ไม่ตัด PTT ระหว่างผู้พูด
* ค่าเหล่านี้เป็น software timing ไม่ใช่การปรับ latency ของเสียงหรือ codec
  และควรทดสอบกับวิทยุ/วงจร interface จริงก่อนใช้งาน
