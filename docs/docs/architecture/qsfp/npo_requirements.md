---
slug: /qsfp/npo_requirements
---

# FBOSS Requirements for NPO Switch

## Scope

This document captures requirements to the FBOSS NPO system, including hardware architecture and software functions.

There are different levels of the requirements:

- **Must Have (MH):** The system must satisfy “must have” requirements. By default, all requirements are “must have” unless they are explicitly specified otherwise.
- **Strong Desire (SD):** The system must support “strong desire” requirements. There is a clear timeline when the requirements will be fully supported, if it is not supported yet. If the requirement is on HW and is not supported from HW EVT, which phase of HW NPI with respin or not must be approved by Meta.
- **Wish List (WL):** “Wish list” requirements are what Meta is evaluating. Any limitation on the system to support this type of requirements shall be explicitly stated by the system vendor.

## Terminology

- **OE** = Optical Engine
- **PLS** = Pluggable Laser Source
- **ELS** = External Laser Source (interchangeable with PLS)
- **ELSFP** = External Laser Small Form Factor Pluggable (ELSFP and PLS are used interchangeably in this document)
- **ILS** = Internal Laser Source
- **MCU** = Microcontroller Unit

## System Architecture

The overall requirement is for the switch to follow the FBOSS BMC-Lite architecture or as communicated by Meta. The depictions below are examples of designs that can facilitate easier HW - SW integration between NPO modules and FBOSS software (i.e. QSFP service and LED Service). For more information about FBOSS requirements you can refer to [Meta Switch Architecture](https://meta.github.io/fboss/docs/architecture/meta_switch_architecture/).

Below are some of the possible designs for integrating NPO to a switch. Specific FBOSS requirements will follow.

![NPO Hardware with ELS](/img/optics/fboss_npo_els_arch.png)

*Diagram 1: NPO Hardware with ELS*

![NPO Hardware with ILS](/img/optics/fboss_npo_ils_arch.png)

*Diagram 2: NPO Hardware with ILS*

![NPOs with a Host PCB board](/img/optics/fboss_npo_host_pcb_arch.png)

*Diagram 3: NPOs with a Host PCB board*

## Hardware Requirements

### Requirements for Switch Vendors

#### NPO Vendor Integration

1. The switch shall have a single vendor source/Part Number for all NPOs within a single switch, unless otherwise accepted by Meta.

#### I2C

1. Each NPO shall have a dedicated, non-shared I2C bus from the FPGA, supporting a minimum bus speed of 1 MHz.

#### GPIO

1. The NPO may expose a combined ModPrsL/LPModeL tri-level pin. The switch FPGA/CPLD shall decode it into separate NPO-present and low-power signals, and the BSP shall expose them through the same interfaces as for pluggable optics (`xcvr_present` and `xcvr_low_power`). See the [BSP API specification](https://meta.github.io/fboss/docs/platform/bsp_api_specification/).
    - If the NPO instead exposes separate Module Present and Low Power pins (see GPIO under Requirements for NPO Vendors), the switch FPGA/CPLD shall connect them directly without the tri-level decode, and the BSP shall expose the same interfaces.
2. In ELS design, `xcvr_present` shall report the AND of NPO presence and ELSFP presence. In ILS design, `xcvr_present` reports the NPO presence. How this is implemented is up to the switch vendor.
    - Hint: Potentially, the ELSFP presence pin (ELS_PrsL) can be routed to the switch FPGA/CPLD as well as to the NPO, and the AND is done in the FPGA/CPLD or in the BSP.
    - A deasserted `xcvr_present` shall not block the NPO reset, low power control or I2C access, so that the software can keep managing the NPO while the ELSFP is removed.

#### LEDs

1. There shall be a tri-color (red, yellow, blue) front panel LED per front panel fiber port.
2. The LEDs will be driven by FBOSS software through the FPGA/CPLD.

#### NPOs with a Host PCB Assembly

For designs that co-package the NPOs in a secondary PCB (Diagram 3); in case of presence of active components on the PCB (e.g. temperature sensors, voltage regulators, etc.):

1. The BSP shall expose access for FBOSS software to those components for monitoring / programmability via [Platform Manager](https://meta.github.io/fboss/docs/platform/platform_manager/).
2. The NPO Host PCB shall incorporate a Meta EEPROM for the manufacturing and version details of the PCB in accordance with [Meta EEPROM specifications](https://meta.github.io/fboss/docs/platform/meta_eeprom_format_v6/).

### Requirements for NPO Vendors

#### OE and ELSFP Control Management

1. The NPO shall have an MCU that implements the CMIS interface and abstracts the functioning of the Optical Engine and Pluggable Laser Source (if applicable) from the software.
2. One NPO shall not support more than the maximum number of lanes supported by CMIS.
3. In ELS design, there shall be a 1:1 mapping between an NPO and an ELSFP. The software models the NPO and its ELSFP as one pluggable device: it sees only the NPO I2C interface and the NPO GPIO pins, never those of the ELSFP.
4. As long as the switch is powered on, the software shall be able to communicate with the NPO MCU and program and monitor the OE and ELSFP constantly independent of the ASIC power-up/ready status.
5. Different ELSFPs and/or different OE shall be transparent to the software, from the programming model aspect, except for tuning parameters.
6. In ELS design, the ELSFP management interface (I2C, interrupt and presence) shall be connected to the NPO MCU, and the NPO MCU enables the ELSFP ports from its Datapath State Machine. The host never accesses the ELSFP directly. The only exception is ELSFP presence, which the switch also reports to the software through `xcvr_present` (see GPIO under Requirements for Switch Vendors).
7. All NPOs on a platform shall use the same configuration (ELSFP management architecture, ELSFP port-enable owner, CDB instances and copy page base and layout), so the software does not need per-module handling.

#### NPO Optical Engine

1. The OE should be capable of generating and checking PRBS on the optical line side (**WL**).
2. The OE should be capable of generating and checking PRBS on the electrical system side (**WL**).

#### GPIO

1. The NPO shall expose the following pins to the CPLD/FPGA:
    - **Reset:**
        - A single reset pin that controls the reset of the NPO MCU, OE and ELSFP, regardless of their state.
        - Resetting should bring the NPO MCU, OE and ELSFP into a clean state as if just after power-on.
    - **Module Present / Low Power:** a combined ModPrsL/LPModeL tri-level pin, which the switch decodes into separate controls (see GPIO under Hardware Requirements for Switch Vendors).
        - Module Present: indicates the presence of the corresponding NPO (the NPO is not hot-pluggable). In ELS design, the switch ANDs it with the ELSFP presence (see GPIO under Requirements for Switch Vendors), and the NPO also reports the ELSFP presence in its CMIS memory map (see ELSFP Monitoring).
        - Low Power: enables and clears low power mode on both the OE and the ELSFP. The NPO MCU takes the ELSFP in and out of low power through the ELSFP's CMIS registers, since the ELSFP LPModeL pin is held asserted in hardware.
        - Caveat: If the NPO exposes separate Module Present and Low Power pins instead of the tri-level pin, the behavior of each pin stays as above.

## Software Requirements

### Requirements for Switch Vendors

#### I2C and GPIO access

1. The BSP shall expose the same interfaces to software as it does for the pluggable optics. For example:
    - `/run/devmap/xcvrs/xcvr_io_1`
    - `/run/devmap/xcvrs/xcvr_ctrl_1/xcvr_reset_1`
    - `/run/devmap/xcvrs/xcvr_ctrl_1/xcvr_present_1` (in ELS design, the AND of NPO presence and ELSFP presence; see GPIO under Hardware Requirements for Switch Vendors)
    - `/run/devmap/xcvrs/xcvr_ctrl_1/xcvr_low_power_1`
2. Software will communicate with the NPO MCU over I2C using linux standard ioctl calls to `/run/devmap/xcvrs/xcvr_io_X`.
3. The BSP shall expose the interfaces for LED programming for colors (blue and amber) and blink capability.
4. For the complete and most recent BSP specification, refer to [https://meta.github.io/fboss/docs/platform/bsp_api_specification/](https://meta.github.io/fboss/docs/platform/bsp_api_specification/)

### Requirements for NPO Vendors

#### CMIS

1. The NPO shall support CMIS 5.3 or newer.
2. The NPO shall not support more than the maximum lanes defined by CMIS.
    - For example, CMIS 5.3 supports core management features on 4 x 8 lanes.
3. The NPO shall report in byte 0 of Lower Page 00h an SFF-8024 identifier that is unique to NPOs, preferably with different identifiers for ILS and ELS NPOs. The identifier values shall be agreed with Meta.
4. The NPO MCU shall support I2C at 1 MHz (Fast-mode Plus). 400 kHz is not acceptable without Meta approval.

#### Datapath Programming

1. Software shall only communicate with the NPO for reading, programming and monitoring. Any internal calibration or communication between OE or ELSFP shall be orchestrated by the NPO firmware and shall be transparent to FBOSS software.
    - The time needed to finish the internal calibration shall be within the advertised time for datapath initialization defined in byte 144 in page 01h in CMIS 5.3.
    - This includes the ELSFP output fiber check, which the NPO MCU runs.
2. The NPO shall implement the CMIS standard Module State Machine and Datapath State Machine, exposing the same control registers for datapath programming as a standard pluggable transceiver.
    - Vendor-specific pages may extend the standard controls (for example the Page 10h signal integrity settings) but shall not replace them.
3. All NPO devices on the switch shall be independently and simultaneously programmable in a multi-threaded environment. FBOSS will guarantee that I2C reads and writes to each NPO will be serialized.
4. The cumulative time for completing datapath programming and achieving link up for all NPO ports on the switch shall be less than 10 seconds.

#### Features

##### Firmware Upgrade: NPO and ELSFP

1. Software will use the NPO MCU to upgrade firmware for various components (NPO MCU, OE, and ELSFP) via standard CDB procedures.
2. The cumulative time for firmware upgrade of all components - including all NPO MCUs, all OEs and all ELSFPs - should be less than 5 minutes (**SD**) or 10 minutes (**MH**).
3. If the firmware upgrade for the NPO or the ELSFP is interrupted, the component shall recover itself with the old firmware automatically after a reset.
4. The NPO image and the ELSFP image are separate images. The NPO image is downloaded through CDB instance 1, and the ELSFP image through CDB instance 2 of the NPO. The reason for separate NPO and ELSFP images is to avoid coupling the NPO image with specific ELSFP vendors, as Meta may source ELSFPs from any vendor it approves.
5. FBOSS reads the vendor name, part number and firmware version of the ELSFP from the ELSFP pages reflected in the NPO memory map (see ELSFP Monitoring) to decide whether the ELSFP needs an upgrade, and then downloads the ELSFP image through CDB instance 2.
6. The NPO shall support two CDB instances and shall relay every CDB command written to CDB instance 2 to the ELSFP, returning the ELSFP's reply and status on CDB instance 2. There shall be no other upgrade path: the host never upgrades the ELSFP directly.
7. On CDB instance 2, Get Firmware Info and Firmware Management Features shall return the ELSFP's values, not the NPO's.
8. If both the NPO image and the ELSFP image need an upgrade, FBOSS upgrades the NPO first and then the ELSFP. The NPO shall support this order: once running its new committed image, it shall accept and apply the ELSFP image when FBOSS asks for ELSFP upgrade.
9. For an ELSFP image, the NPO shall finish programming the ELSFP before it reports that the firmware download completed successfully. FBOSS resets the module only after the Commit Firmware Image command completes, so that the reset neither interrupts the ELSFP upgrade nor makes the ELSFP fall back to its previously committed image.
10. After an ELSFP image download, FBOSS sends the CDB Run Firmware Image and Commit Firmware Image commands on CDB instance 2, and the NPO shall forward them to the ELSFP. The NPO shall report Run Firmware Image as complete only once the ELSFP is running the new image.
11. After an ELSFP upgrade, the NPO MCU shall refresh the reflected ELSFP pages as soon as the ELSFP is running its new image, without waiting for the next periodic refresh. FBOSS will wait at most 10 seconds for the reflected pages to show the new ELSFP firmware version, counted from when the Commit Firmware Image command completes, or, if FBOSS resets the module, from when the NPO is ready again after the reset.

##### ELSFP Monitoring

1. The NPO MCU shall be able to read all diagnostics from the ELSFP as if it were reading the same diagnostics from a pluggable optic.
    - The NPO MCU shall
        - Mirror ELSFP alarm and warning flags into standard CMIS flags that assert IntL, and laser temperature into standard or auxiliary monitors
        - Report ELS input power and the 12 V rail through the CMIS VDM observables (IDs 84 and 83)
    - In addition, the NPO MCU shall memory-map the ELSFP EEPROM in CMIS custom pages, bank 0, **read-only** to the host, containing at least the ELSFP Lower page and pages 00h–03h, 1Ah, 1Bh, 9Fh and A0h–AFh. Each banked ELSFP page/bank pair gets its own page. The reflected pages shall start either at a base page agreed with Meta, or at a base page given by a dedicated register in the NPO memory map, and the NPO vendor shall state the page layout in its memory map. The ELSFP flags and laser temperature in these pages and in the standard pages should match; any differences will be used for debugging.
    - The NPO MCU shall refresh the raw ELSFP values in the read-only copy pages at least every 5 seconds, whether or not the ELSFP interrupts the NPO MCU.
2. In ELS design, the NPO shall report the presence of the ELSFP in a presence bit in its CMIS memory map.
    - The NPO MCU senses the ELSFP presence pin (ELS_PrsL) directly. If the switch also senses this pin (see GPIO under Hardware Requirements for Switch Vendors), the NPO input shall not load the line, including when the NPO is unpowered or in reset.
    - The location of the presence bit in the NPO EEPROM shall be agreed with Meta.
        - FBOSS detects the NPO and the ELSFP together through `xcvr_present` (see GPIO under Hardware Requirements for Switch Vendors). When `xcvr_present` is deasserted and the NPO still responds, FBOSS reads this presence bit to tell a missing ELSFP from a missing NPO.
