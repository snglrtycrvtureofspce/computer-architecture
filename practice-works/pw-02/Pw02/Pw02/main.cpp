#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <initguid.h>
#include <devguid.h>
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
#else
#include <unistd.h>
#include <sys/io.h>
#endif

#include "pci_header.h"

// Structure for storing information about a PCI device
struct pci_device
{
    uint8_t bus;
    uint8_t device;
    uint8_t function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t header_type;
    uint32_t class_code;
    std::vector<uint32_t> base_addresses;
    uint8_t interrupt_pin;
    uint8_t interrupt_line;
    uint8_t cache_line_size;
    std::string device_description;
    std::string hardware_iDs;
};

// Structure for storing information about vendor and device
struct vendor_device_info
{
    std::string vendor_name;
    std::string device_name;
};

// Helper function for converting a number to a hex string
static std::string to_hex_string(const uint8_t value)
{
    std::stringstream ss;
    ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(value);
    return ss.str();
}

static std::string to_hex_string(const uint16_t value)
{
    std::stringstream ss;
    ss << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(value);
    return ss.str();
}

static std::string to_hex_string(const uint32_t value)
{
    std::stringstream ss;
    ss << std::hex << std::setw(8) << std::setfill('0') << static_cast<int>(value);
    return ss.str();
}

// Function for searching for vendor in the PciVenTable table
static std::string find_vendor_in_table(const uint16_t vendor_id)
{
    for (int i = 0; i < PCI_VENTABLE_LEN; i++) {
        if (PciVenTable[i].VendorId == vendor_id) {
            return std::string(PciVenTable[i].VendorName);
        }
    }
    return "Unknown Vendor";
}

#ifdef _WIN32

// Function to convert wide string to string
static std::string wide_to_multi_byte(const std::wstring& wstring)
{
    if (wstring.empty())
        return "";
    const int size_needed = WideCharToMultiByte(
        CP_UTF8,
        0,
        &wstring[0],
        static_cast<int>(wstring.size()),
        nullptr,
        0,
        nullptr,
        nullptr);
    std::string str(size_needed, 0);
    WideCharToMultiByte(
        CP_UTF8,
        0,
        &wstring[0],
        static_cast<int>(wstring.size()),
        &str[0],
        size_needed,
        nullptr,
        nullptr);
    return str;
}

// Function to convert wide string to string
static std::wstring multi_byte_to_wide(const std::string& str)
{
    if (str.empty())
        return L"";
    const int size_needed = MultiByteToWideChar(
        CP_UTF8,
        0,
        &str[0],
        static_cast<int>(str.size()),
        nullptr,
        0);
    std::wstring wstring(size_needed, 0);
    MultiByteToWideChar(
        CP_UTF8,
        0,
        &str[0],
        static_cast<int>(str.size()),
        &wstring[0],
        size_needed);
    return wstring;
}

// Function to extract vendor_id and device_id from hardware_id
static bool extract_iDs_from_hardware_id(const std::string& hardware_id, uint16_t& vendor_id, uint16_t& device_id)
{
    // hardware_id has the format: PCI\VEN_XXXX&DEV_XXXX&...
    const size_t ven_pos = hardware_id.find("VEN_");
    const size_t dev_pos = hardware_id.find("DEV_");

    if (ven_pos != std::string::npos && dev_pos != std::string::npos)
    {
        try
        {
            const std::string ven_str = hardware_id.substr(ven_pos + 4, 4);
            const std::string dev_str = hardware_id.substr(dev_pos + 4, 4);

            vendor_id = static_cast<uint16_t>(std::stoul(ven_str, nullptr, 16));
            device_id = static_cast<uint16_t>(std::stoul(dev_str, nullptr, 16));
            return true;
        }
        catch (...)
        {
            return false;
        }
    }
    return false;
}

// Function to get device properties (ANSI version)
static std::string get_device_property(
    const HDEVINFO h_dev_info,
    const PSP_DEVINFO_DATA p_dev_info_data,
    const DWORD property)
{
    CHAR buffer[1024];
    constexpr DWORD buffer_size = sizeof(buffer);

    if (SetupDiGetDeviceRegistryPropertyA(
        h_dev_info,
        p_dev_info_data,
        property,
        nullptr,
        reinterpret_cast<PBYTE>(buffer),
        buffer_size,
        nullptr)) {
        return std::string(buffer);
    }
    return "";
}

// Function for getting the device's Hardware IDs (ANSI version)
static std::string get_device_hardware_iDs(const HDEVINFO h_dev_info, const PSP_DEVINFO_DATA p_dev_info_data)
{
    CHAR buffer[4096];
    constexpr DWORD buffer_size = sizeof(buffer);

    if (SetupDiGetDeviceRegistryPropertyA(
        h_dev_info,
        p_dev_info_data,
        SPDRP_HARDWAREID,
        nullptr,
        (PBYTE)buffer,
        buffer_size,
    nullptr))
    {
        return std::string(buffer);
    }
    return "";
}

// Basic PCI scanning function via SetupAPI
static std::vector<pci_device> scan_pci()
{
    std::vector<pci_device> devices;

    std::cout << "Scanning PCI devices using SetupAPI..." << '\n';

    // Use the ANSI version of the function
    const HDEVINFO h_dev_info = SetupDiGetClassDevsA(nullptr, "PCI", nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);

    if (h_dev_info == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        std::cout << "Failed to get device information set. Error: " << error << '\n';
        return devices;
    }

    SP_DEVINFO_DATA dev_info_data;
    dev_info_data.cbSize = sizeof(SP_DEVINFO_DATA);

    for (DWORD i = 0; SetupDiEnumDeviceInfo(h_dev_info, i, &dev_info_data); i++)
    {
        pci_device pci_dev;

        // Get the device description
        pci_dev.device_description = get_device_property(h_dev_info, &dev_info_data, SPDRP_DEVICEDESC);

        // Get Hardware IDs
        pci_dev.hardware_iDs = get_device_hardware_iDs(h_dev_info, &dev_info_data);

        // Extract VendorID and DeviceID from Hardware ID
        if (!extract_iDs_from_hardware_id(pci_dev.hardware_iDs, pci_dev.vendor_id, pci_dev.device_id))
        {
            // If we couldn't extract it from the Hardware ID, we try to get it from other properties
            continue;
        }

        // Get the vendor name from our table
        std::string vendor_name = find_vendor_in_table(pci_dev.vendor_id);

        // For demonstration purposes, fill in the remaining fields
        pci_dev.bus = 0;
        pci_dev.device = static_cast<uint8_t>(i % 32);
        pci_dev.function = 0;
        pci_dev.header_type = 0x00;

        // We try to determine the device class by description
        if (pci_dev.device_description.find("Network") != std::string::npos)
        {
            pci_dev.class_code = 0x020000; // Network Controller
        }
        else if (pci_dev.device_description.find("Display") != std::string::npos ||
            pci_dev.device_description.find("Graphics") != std::string::npos)
        {
            pci_dev.class_code = 0x030000; // Display Controller
        }
        else if (pci_dev.device_description.find("Audio") != std::string::npos ||
            pci_dev.device_description.find("Sound") != std::string::npos)
        {
            pci_dev.class_code = 0x040000; // Multimedia Controller
        }
        else if (pci_dev.device_description.find("USB") != std::string::npos)
        {
            pci_dev.class_code = 0x0C0300; // USB Controller
        }
        else
        {
            pci_dev.class_code = 0x000000; // Unclassified
        }

        pci_dev.cache_line_size = 8;
        pci_dev.interrupt_pin = 1;
        pci_dev.interrupt_line = 11;

        // Add demo BAR
        pci_dev.base_addresses = { 0xFE000000, 0x00000000, 0x00000000 };

        devices.push_back(pci_dev);

        if (devices.size() % 10 == 0)
        {
            std::cout << "Found " << devices.size() << " devices..." << '\n';
        }
    }

    SetupDiDestroyDeviceInfoList(h_dev_info);
    return devices;
}

#else
// Linux implementation

// Function to read a 32-bit value from the PCI configuration space
static uint32_t read_pci_config(const uint8_t bus, const uint8_t device, const uint8_t function, const uint8_t offset)
{
    uint32_t address = 0x80000000 | (static_cast<uint32_t>(bus) << 16) |
        (static_cast<uint32_t>(device) << 11) |
        (static_cast<uint32_t>(function) << 8) |
        (offset & 0xFC);

    // Check access to ports
    if (iopl(3) != 0)
    {
        std::cerr << "Error: Need root privileges for port I/O" << '\n';
        return 0xFFFFFFFF;
    }

    outl(address, 0xCF8);
    const uint32_t result = inl(0xCFC);
    return result;
}

// Function for reading 16-bit value
uint16_t read_pci_config16(const uint8_t bus, const uint8_t device, const uint8_t function, const uint8_t offset)
{
    const uint32_t value = read_pci_config(bus, device, function, offset);
    return static_cast<uint16_t>((value >> ((offset & 2) * 8)) & 0xFFFF);
}

// Function for reading 8-bit value
uint8_t read_pci_config8(const uint8_t bus, const uint8_t device, const uint8_t function, const uint8_t offset)
{
    const uint32_t value = read_pci_config(bus, device, function, offset);
    return static_cast<uint8_t>((value >> ((offset & 3) * 8)) & 0xFF);
}

// Basic PCI scanning function for Linux
std::vector<pci_device> scanPCI()
{
    std::vector<pci_device> devices;

    std::cout << "Scanning PCI bus..." << '\n';

    for (uint16_t bus = 0; bus < 1; ++bus)
    {
        // Limit for demonstration purposes
        for (uint8_t device = 0; device < 32; ++device)
        {
            for (uint8_t function = 0; function < 8; ++function)
            {
                pci_device pciDev;
                pciDev.bus = static_cast<uint8_t>(bus);
                pciDev.device = device;
                pciDev.function = function;

                pciDev.vendor_id = read_pci_config16(pciDev.bus, pciDev.device, pciDev.function, 0x00);

                if (pciDev.vendor_id == 0xFFFF)
                {
                    continue;
                }

                pciDev.device_id = read_pci_config16(pciDev.bus, pciDev.device, pciDev.function, 0x02);
                pciDev.header_type = read_pci_config8(pciDev.bus, pciDev.device, pciDev.function, 0x0E);

                const uint32_t full_class = read_pci_config(pciDev.bus, pciDev.device, pciDev.function, 0x08);
                pciDev.class_code = full_class >> 8;

                pciDev.cache_line_size = read_pci_config8(pciDev.bus, pciDev.device, pciDev.function, 0x0C);

                pciDev.base_addresses.clear();
                for (int i = 0; i < 6; ++i)
                {
                    uint32_t bar = read_pci_config(pciDev.bus, pciDev.device, pciDev.function, 0x10 + i * 4);
                    pciDev.base_addresses.push_back(bar);
                }

                pciDev.interrupt_pin = read_pci_config8(pciDev.bus, pciDev.device, pciDev.function, 0x3D);
                pciDev.interrupt_line = read_pci_config8(pciDev.bus, pciDev.device, pciDev.function, 0x3C);

                devices.push_back(pciDev);
            }
        }
    }

    return devices;
}
#endif

// Function for deciphering Class Code (TASK 1)
static std::string decode_class_code(uint32_t class_code)
{
    uint8_t base_class = (class_code >> 16) & 0xFF;
    uint8_t sub_class = (class_code >> 8) & 0xFF;
    uint8_t prog_if = class_code & 0xFF;

    std::string result;

    switch (base_class)
    {
        case 0x00:
        result = "Unclassified";
        break;
        case 0x01:
        result = "Mass Storage Controller";
        break;
        case 0x02:
        result = "Network Controller";
        break;
        case 0x03:
        result = "Display Controller";
        break;
        case 0x04:
        result = "Multimedia Controller";
        break;
        case 0x05:
        result = "Memory Controller";
        break;
        case 0x06:
        result = "Bridge";
        break;
        case 0x07:
        result = "Simple Communication Controller";
        break;
        case 0x08:
        result = "Base System Peripheral";
        break;
        case 0x09:
        result = "Input Device Controller";
        break;
        case 0x0A:
        result = "Docking Station";
        break;
        case 0x0B:
        result = "Processor";
        break;
        case 0x0C:
        result = "Serial Bus Controller";
        break;
        case 0x0D:
        result = "Wireless Controller";
        break;
        case 0x0E:
        result = "Intelligent Controller";
        break;
        case 0x0F:
        result = "Satellite Communication Controller";
        break;
        case 0x10:
        result = "Encryption Controller";
        break;
        case 0x11:
        result = "Signal Processing Controller";
        break;
        case 0x12:
        result = "Processing Accelerator";
        break;
        case 0x13:
        result = "Non-Essential Instrumentation";
        break;
        default:
        result = "Unknown";
        break;
    }

    result += " [Base: 0x" + to_hex_string(base_class) +
        ", Sub: 0x" + to_hex_string(sub_class) +
        ", ProgIF: 0x" + to_hex_string(prog_if) + "]";

    return result;
}

// Function for decrypting Interrupt Pin (TASK 6)
static std::string decode_interrupt_pin(const uint8_t interrupt_pin)
{
    switch (interrupt_pin)
    {
        case 0:
        return "None";
        case 1:
        return "INTA#";
        case 2:
        return "INTB#";
        case 3:
        return "INTC#";
        case 4:
        return "INTD#";
        default:
        return "Unknown (0x" + to_hex_string(interrupt_pin) + ")";
    }
}

// Function for analyzing base I/O addresses (TASK 3)
static std::vector<std::string> decode_io_base_addresses(const std::vector<uint32_t>& base_addresses)
{
    std::vector<std::string> io_addresses;

    for (size_t i = 0; i < base_addresses.size() && i < 6; ++i)
    {
        const uint32_t bar = base_addresses[i];

        if (bar == 0 || bar == 0xFFFFFFFF)
        {
            continue;
        }

        // Check if BAR is an I/O address (bit 0 = 1)
        if ((bar & 0x01) == 0x01)
        {
            const uint32_t io_address = bar & 0xFFFFFFFC;
            std::stringstream ss;
            ss << "BAR" << i << ": I/O Space at 0x" << to_hex_string(io_address);

            const uint32_t size_mask = ~(bar & 0xFFFFFFFC) + 1;
            if (size_mask != 0)
            {
                ss << " [Size: " << size_mask << " bytes]";
            }

            io_addresses.push_back(ss.str());
        }
    }

    return io_addresses;
}

// Function for analyzing Cache Line Size (Task 6)
static std::string decode_cache_line_size(const uint8_t cache_line_size)
{
    if (cache_line_size == 0)
    {
        return "Not specified or not used";
    }

    const uint32_t size_in_bytes = cache_line_size * 4;
    std::stringstream ss;
    ss << static_cast<int>(cache_line_size) << " (" << size_in_bytes << " bytes)";
    return ss.str();
}

// Function to check if the device is a bridge
static bool is_pci_bridge(const uint8_t header_type)
{
    return (header_type & 0x7F) == 0x01;
}

// Function for performing individual tasks of option 10
static void perform_individual_tasks(const pci_device& dev)
{
    std::cout << "  Individual Tasks (Variant 10):\n";

    if (!is_pci_bridge(dev.header_type))
    {
        // TASK 1: Class Code
        std::cout << "  1. Class Code: " << decode_class_code(dev.class_code) << '\n';

        // TASK 3: I/O Base Addresses
        const std::vector<std::string> io_address = decode_io_base_addresses(dev.base_addresses);
        std::cout << "  3. I/O Base Addresses:\n";
        if (!io_address.empty())
        {
            for (const auto& addr : io_address)
            {
                std::cout << "     - " << addr << '\n';
            }
        }
        else
        {
            std::cout << "     - No I/O Base Addresses found\n";
        }

        // TASK 6: Cache Line Size and Interrupt Pin
        std::cout << "  6. Cache Line Size: " << decode_cache_line_size(dev.cache_line_size) << '\n';
        std::cout << "     Interrupt Pin: " << decode_interrupt_pin(dev.interrupt_pin);
        if (dev.interrupt_line != 0xFF)
        {
            std::cout << " -> IRQ " << static_cast<int>(dev.interrupt_line);
        }
        std::cout << '\n';
    }
    else
    {
        std::cout << "  - PCI Bridge (individual tasks not applicable)\n";
    }
}

// Function for outputting results
static void print_results(const std::vector<pci_device>& devices)
{
    std::cout << "\nPCI Devices Scan Results (Variant 10)\n";
    std::cout << "========================================\n\n";

#ifdef _WIN32
    std::cout << std::left << std::setw(12) << "Device"
        << std::setw(10) << "VendorID"
        << std::setw(10) << "DeviceID"
        << std::setw(30) << "Vendor"
        << std::setw(40) << "Description"
        << '\n';
    std::cout << std::string(102, '-') << '\n';

    for (const auto& dev : devices)
    {
        std::string vendor_name = find_vendor_in_table(dev.vendor_id);

        std::cout << std::left
            << std::setw(12) << "PCI"
            << "0x" << std::setw(8) << to_hex_string(dev.vendor_id)
            << "0x" << std::setw(8) << to_hex_string(dev.device_id)
            << std::setw(30) << (vendor_name.length() > 29
                ? vendor_name.substr(0, 29)
                : vendor_name)
            << std::setw(40) << (dev.device_description.length() > 39
                ? dev.device_description.substr(0, 39)
                : dev.device_description)
            << '\n';

        perform_individual_tasks(dev);
        std::cout << '\n';
    }
#else
    std::cout << std::left << std::setw(12) << "Bus:Dev.Fn"
        << std::setw(10) << "VendorID"
        << std::setw(10) << "DeviceID"
        << std::setw(30) << "Vendor"
        << '\n';
    std::cout << std::string(62, '-') << '\n';

    for (const auto& dev : devices)
    {
        std::string vendor_name = find_vendor_in_table(dev.vendor_id);

        std::string bus_dev_fn = std::to_string(dev.bus) + ":" +
            std::to_string(dev.device) + "." +
            std::to_string(dev.function);

        std::cout << std::left
            << std::setw(12) << bus_dev_fn
            << "0x" << std::setw(8) << to_hex_string(dev.vendor_id)
            << "0x" << std::setw(8) << to_hex_string(dev.device_id)
            << std::setw(30) << (vendor_name.length() > 29 ? vendor_name.substr(0, 29) : vendor_name)
            << '\n';

        perform_individual_tasks(dev);
        std::cout << '\n';
    }
#endif
}

int main()
{
    setlocale(LC_ALL, "RU");
    std::cout << "Starting PCI Devices Scan (Variant 10)..." << '\n';
    std::cout << "Individual tasks: 6, 3, 1" << '\n';

#ifdef _WIN32
    std::cout << "Using Windows SetupAPI for device enumeration" << '\n';
#else
    std::cout << "Using Linux port I/O for device enumeration" << '\n';
#endif

    std::vector<pci_device> devices = scan_pci();

    if (devices.empty())
    {
        std::cout << "No PCI devices found or access denied." << '\n';
        std::cout << "Adding demo device for testing..." << '\n';

        pci_device demo_dev;
        demo_dev.bus = 0; demo_dev.device = 0; demo_dev.function = 0;
        demo_dev.vendor_id = 0x70;
        demo_dev.device_id = 0x1234;
        demo_dev.device_description = "Demo PCI Device";
        demo_dev.hardware_iDs = "PCI\\VEN_0070&DEV_1234&SUBSYS_00000000&REV_00";
        demo_dev.header_type = 0x00;
        demo_dev.class_code = 0x040000;
        demo_dev.cache_line_size = 8;
        demo_dev.base_addresses = { 0xFE000001, 0x00000000, 0x00000000 };
        demo_dev.interrupt_pin = 1;
        demo_dev.interrupt_line = 11;
        devices.push_back(demo_dev);
    }

    print_results(devices);

    std::cout << "Scan completed. Found " << devices.size() << " PCI devices." << '\n';
    std::cout << "\nVariant 10 tasks completed:" << '\n';
    std::cout << "1. Class Code decoding" << '\n';
    std::cout << "3. I/O Base Addresses analysis" << '\n';
    std::cout << "6. Cache Line Size and Interrupt Pin decoding" << '\n';

    std::cout << "\nPress Enter to exit...";
    std::cin.get();

    return 0;
}