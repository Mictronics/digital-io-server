/*
  This file is part of Digital IO Server.

  Digital IO Server is a simple SCPI server for Arduino Uno based devices
  that allows to control digital input and output pins over Ethernet.
  It uses the Vrekrer SCPI parser library to parse SCPI commands.

  It is designed to be used with the Keyestudio 5500 board or Arduino Uno with Ethernet shield.

  Copyright(c) 2025 Michael Wolf <michael @mictronics.de>

  Digital IO Server is free software : you can redistribute it and / or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  any later version.

  Digital IO Server is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with Digital IO Server.If not, see http: // www.gnu.org/licenses/.
*/
// Increase the buffer length since we need to process longer messages
#define SCPI_BUFFER_LENGTH 128
#include <Arduino.h>
#include <EEPROM.h>
#include <SPI.h>
#include <Ethernet.h>
#include <Vrekrer_scpi_parser.h>
#define UNUSED(x) (void)(x)

// Digital input pins
const int DIn[6] = {14, 15, 16, 17, 18, 19};
// Digital output pins
const int DOut[8] = {0, 1, 2, 3, 4, 5, 6, 7};
#define EE_ADDR_LAN_CONFIG 0
struct
{
  uint16_t valid = 0;
  IPAddress ip = {192, 168, 178, 232};
  IPAddress gateway = {192, 168, 178, 1};
  IPAddress subnet = {255, 255, 255, 0};
  uint16_t port = 5025;
} lanConfig;
byte mac[] = {0xA8, 0x61, 0x0A, 0xAE, 0xA8, 0x06};
EthernetServer server = EthernetServer(lanConfig.port);

// Create simulated instrument
SCPI_Parser instrument;

// Declare reset function @ address 0
void (*resetFunc)(void) = 0;

/**
 * @brief Ident command handler
 *
 * This function handles the *IDN? command, which returns the instrument identification.
 *
 */
static void Ident(SCPI_C commands, SCPI_Parameters parameters, Stream &interface)
{
  UNUSED(parameters);
  UNUSED(commands);
  UNUSED(interface);
  // valid IDN
  interface.println("Mictronics,DigitalIO,2025,Michael Wolf");
}

/**
 * @brief Reset command handler
 *
 * This function handles the *RST command, which resets the instrument.
 * It sets all digital output pins to LOW and initializes them.
 *
 */
static void Reset(SCPI_C commands, SCPI_Parameters parameters, Stream &interface)
{
  UNUSED(parameters);
  UNUSED(commands);
  UNUSED(interface);
  for (int i = 0; i < 8; i++)
  {
    pinMode(DOut[i], OUTPUT);
    digitalWrite(DOut[i], LOW);
  }
}

/**
 * @brief Reboot command handler
 * This function handles the SYSTem:REBoot command, which reboots the instrument.
 *
 */
static void Reboot(SCPI_C commands, SCPI_Parameters parameters, Stream &interface)
{
  UNUSED(parameters);
  UNUSED(commands);
  UNUSED(interface);
  resetFunc(); // call reset
}

/**
 * @brief Set default LAN configuration
 *
 * This function sets the default LAN configuration in EEPROM.
 * It initializes the IP address, gateway, subnet mask, and port.
 * The valid flag is set to 0xDEAD to indicate that the configuration is valid.
 * After setting the configuration, it calls the reset function to apply changes.
 * This function is called if the EEPROM does not contain a valid LAN configuration.
 *
 */
static void SetDefaultLanConfig()
{
  lanConfig.ip[0] = 192;
  lanConfig.ip[1] = 168;
  lanConfig.ip[2] = 178;
  lanConfig.ip[3] = 232;
  lanConfig.gateway[0] = 192;
  lanConfig.gateway[1] = 168;
  lanConfig.gateway[2] = 178;
  lanConfig.gateway[3] = 1;
  lanConfig.subnet[0] = 255;
  lanConfig.subnet[1] = 255;
  lanConfig.subnet[2] = 255;
  lanConfig.subnet[3] = 0;
  lanConfig.port = 5025;
  lanConfig.valid = 0xDEAD;
  EEPROM.put(EE_ADDR_LAN_CONFIG, lanConfig);
  resetFunc(); // call reset
}

/**
 * @brief Get the last error message
 *
 * This function retrieves the last error message from the instrument.
 *
 */
static void GetLastError(SCPI_C commands, SCPI_P parameters, Stream &interface)
{
  UNUSED(commands);
  UNUSED(parameters);
  switch (instrument.last_error)
  {
  case SCPI_Parser::ErrorCode::BufferOverflow:
    interface.println(F("3, Buffer overflow error"));
    break;
  case SCPI_Parser::ErrorCode::Timeout:
    interface.println(F("2, Communication timeout error"));
    break;
  case SCPI_Parser::ErrorCode::UnknownCommand:
    interface.println(F("1, Unknown command received"));
    break;
  case SCPI_Parser::ErrorCode::NoError:
    interface.println(F("0, No Error"));
    break;
  case SCPI_Parser::ErrorCode::InvalidParameter:
    interface.println(F("4, Invalid parameter"));
    break;
  }
  instrument.last_error = SCPI_Parser::ErrorCode::NoError;
}

/**
 * @brief Error handler for SCPI commands
 * This function is called every time an error occurs during command processing.
 *
 */
static void ErrorHandler(SCPI_C commands, SCPI_P parameters, Stream &interface)
{
  /*
    For BufferOverflow errors, the rest of the message, still in the interface
    buffer or not yet received, will be processed later and probably
    trigger another kind of error.
    Here we flush the incoming message
  */
  if (instrument.last_error == SCPI_Parser::ErrorCode::BufferOverflow)
  {
    delay(2);
    while (interface.available())
    {
      delay(2);
      interface.read();
    }
  }
  GetLastError(commands, parameters, interface);
}

/**
 * @brief Get LAN configuration
 *
 * This function retrieves the current LAN configuration from the EEPROM.
 * It prints the IP address, gateway, subnet mask, and port to the interface.
 * The format is: <IP>,<Gateway>,<Subnet>,<Port>
 *
 */
static void GetLanConfig(SCPI_C commands, SCPI_P parameters, Stream &interface)
{
  UNUSED(parameters);
  UNUSED(commands);
  char s[60];
  sprintf(s, "%u.%u.%u.%u,%u.%u.%u.%u,%u.%u.%u.%u,%u\n",
          lanConfig.ip[0], lanConfig.ip[1], lanConfig.ip[2], lanConfig.ip[3],
          lanConfig.gateway[0], lanConfig.gateway[1], lanConfig.gateway[2], lanConfig.gateway[3],
          lanConfig.subnet[0], lanConfig.subnet[1], lanConfig.subnet[2], lanConfig.subnet[3],
          lanConfig.port);
  interface.print(s);
}

/**
 * @brief Set LAN configuration
 *
 * This function sets the LAN configuration based on the provided parameters.
 * It expects four parameters: IP address, gateway, subnet mask, and port.
 * If the parameters are valid, it updates the LAN configuration in EEPROM.
 *
 */
static void SetLanConfig(SCPI_C commands, SCPI_P parameters, Stream &interface)
{
  UNUSED(commands);
  uint8_t len = parameters.Size();
  if (len != 4)
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
    return;
  }
  // Do not change order! LIFO reading.
  String str_port = String(parameters.Pop());
  String str_subnet = String(parameters.Pop());
  String str_gateway = String(parameters.Pop());
  String str_ip = String(parameters.Pop());
  if (!lanConfig.subnet.fromString(str_subnet))
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
    return;
  }
  if (!lanConfig.gateway.fromString(str_gateway))
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
    return;
  }
  if (!lanConfig.ip.fromString(str_ip))
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
    return;
  }
  lanConfig.port = str_port.toInt();
  if (lanConfig.port == 0)
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
    return;
  }
  lanConfig.valid = 0xDEAD;
  EEPROM.put(EE_ADDR_LAN_CONFIG, lanConfig);
  instrument.last_error = SCPI_Parser::ErrorCode::NoError;
}

/**
 * @brief Query the state of a digital input pin
 *
 * This function handles the DIn<index>? command, which queries the logic state of a digital input pin.
 *
 */
static void QueryDigital_Input(SCPI_C commands, SCPI_P parameters, Stream &interface)
{
  UNUSED(parameters);
  // Get the numeric suffix/index (if any) from the commands
  String header = String(commands.Last());
  header.toUpperCase();
  int suffix = -1;
  sscanf(header.c_str(), "%*[DIGITALIN]%u", &suffix);

  // If the suffix is valid, print the pin's logic state to the interface
  if ((suffix >= 0) && (suffix < 6))
  {
    if (digitalRead(DIn[suffix]) == HIGH)
    {
      interface.println("HIGH");
    }
    else
    { // LOW
      interface.println("LOW");
    }
  }
  else
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
  }
}

/**
 * @brief Write a value to a digital output pin
 * This function handles the DOut<index> state command, which sets the logic state of a digital output pin.
 * It accepts states like "HIGH", "LOW", "ON", "OFF", "1", and "0" in any case combination.
 *
 */
static void QueryDigital_Output(SCPI_C commands, SCPI_P parameters, Stream &interface)
{
  UNUSED(parameters);
  // Get the numeric suffix/index (if any) from the commands
  String header = String(commands.Last());
  header.toUpperCase();
  int suffix = -1;
  sscanf(header.c_str(), "%*[DIGITALOUT]%u", &suffix);

  // If the suffix is valid, print the pin's logic value to the interface
  if ((suffix >= 0) && (suffix < 8))
  {
    if (digitalRead(DOut[suffix]) == HIGH)
    {
      interface.println("HIGH");
    }
    else
    { // LOW
      interface.println("LOW");
    }
  }
  else
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
  }
}

/**
 * @brief Write a value to a digital output pin
 * This function handles the DOut<index> state command, which sets the logic state of a digital output pin.
 * It accepts states like "HIGH", "LOW", "ON", "OFF", "1", and "0" in any case combination.
 */
static void WriteDigital_Output(SCPI_C commands, SCPI_P parameters, Stream &interface)
{
  UNUSED(parameters);
  UNUSED(interface);
  // Get the numeric suffix/index (if any) from the commands
  String header = String(commands.Last());
  header.toUpperCase();
  int suffix = -1;
  sscanf(header.c_str(), "%*[DIGITALOUT]%u", &suffix);

  // If the suffix is valid, use the first parameter (if valid) to set the digital Output
  String first_parameter = String(parameters.First());
  first_parameter.toUpperCase();
  if ((suffix >= 0) && (suffix < 8))
  {
    if ((first_parameter == "HIGH") || (first_parameter == "ON") || (first_parameter == "1"))
    {
      digitalWrite(DOut[suffix], HIGH);
    }
    else if ((first_parameter == "LOW") || (first_parameter == "OFF") || (first_parameter == "0"))
    {
      digitalWrite(DOut[suffix], LOW);
    }
  }
  else
  {
    instrument.last_error = SCPI_Parser::ErrorCode::InvalidParameter;
  }
}

/**
 * @brief Setup function
 *
 * This function initializes the instrument, sets up the digital input and output pins,
 *
 */
void setup()
{
  instrument.RegisterCommand(F("*IDN?"), &Ident);
  instrument.RegisterCommand(F("*RST"), &Reset);
  instrument.RegisterCommand(F("SYSTem:ERRor?"), &GetLastError);
  instrument.RegisterCommand(F("SYSTem:REBoot"), &Reboot);
  instrument.RegisterCommand(F("SYSTem:LAN:CONFig?"), &GetLanConfig);
  instrument.RegisterCommand(F("SYSTem:LAN:CONFig"), &SetLanConfig);
  instrument.RegisterCommand(F("DigitalIn#?"), &QueryDigital_Input);
  instrument.RegisterCommand(F("DigitalOut#"), &WriteDigital_Output);
  instrument.RegisterCommand(F("DigitalOut#?"), &QueryDigital_Output);
  instrument.timeout = 100; // Miliseconds.
  instrument.SetErrorHandler(&ErrorHandler);

  for (int i = 0; i < 6; i++)
  {
    pinMode(DIn[i], INPUT);
  }
  for (int i = 0; i < 8; i++)
  {
    pinMode(DOut[i], OUTPUT);
    digitalWrite(DOut[i], LOW);
  }

  // Read LAN config from EEPROM
  EEPROM.get(EE_ADDR_LAN_CONFIG, lanConfig);
  if (lanConfig.valid != 0xDEAD)
  {
    SetDefaultLanConfig();
  }

  // Initialize the ethernet device
  server = EthernetServer(lanConfig.port);
  Ethernet.begin(mac, lanConfig.ip, lanConfig.gateway, lanConfig.subnet);

  // Start listening for clients
  server.begin();
}

/**
 * @brief Main loop
 *
 * This function runs in a loop, checking for incoming client connections.
 * If a client is connected, it processes the input using the SCPI parser.
 */
void loop()
{
  EthernetClient client = server.available();
  if (client.connected())
  {
    instrument.ProcessInput(client, "\n");
  }
}