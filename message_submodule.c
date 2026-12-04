#include <stdio.h>      //Provides standard input/output functions such as printf(), sscanf(), and snprintf().
#include <libpynq.h>    //Provides the functions needed to control the PYNQ board, UART, switchbox, and LCD.
#include <stdint.h>     //Provides fixed-size integer types such as uint8_t.
#include <string.h>     //Provides string and memory functions such as strcpy(), strlen(), and memcpy().

struct packet_t
{
    long long timestamp;    //Stores the timestamp value that is extracted from the received JSON message.
    char payload[256];       //Stores the payload text that is extracted from the received JSON message.
    float x;                 //Stores the X-coordinate as a numerical floating-point value.
    float y;                 //Stores the Y-coordinate as a numerical floating-point value.
};
//This structure keeps the required data together before it is prepared and sent to the Tracking Submodule.

int main(void)
{
    pynq_init();    //Initializes the PYNQ hardware and prepares the libpynq library for use.

    switchbox_set_pin(IO_AR0, SWB_UART0_RX);    //Connects physical pin AR0 to UART0 RX so data can be received from the Mainframe.
   switchbox_set_pin(IO_AR4, SWB_UART1_TX);   //Connects physical pin AR4 to UART1 TX so data can be sent to the Tracking Submodule.

    uart_init(UART0);    //Initializes UART0, which is used for receiving the JSON message from the Mainframe.
    uart_init(UART1);    //Initializes UART1, which is used for sending the processed data to Tracking.

    uart_reset_fifos(UART0);    //Clears the UART0 FIFO so old received bytes do not interfere with the next JSON message.
    uart_reset_fifos(UART1);    //Clears the UART1 FIFO so old transmitted bytes are removed before new data is sent.

    display_t display;    //Creates a display variable that is used to control the LCD.
    display_init(&display);    //Initializes the LCD so text and colours can be displayed.

    FontxFile font[2];    //Creates the font data needed by the LCD functions.
    InitFontx(font, "../../fonts/ILGH16XB.FNT", "");    //Loads the selected font file that will be used to display the text.
    displaySetFontDirection(&display, TEXT_DIRECTION0);    //Sets the LCD text direction to the normal horizontal direction.

    char input[600];    //Stores the complete JSON message received from the Mainframe.
    char id[32];    //Stores the ID value extracted from the JSON message.
    char payload[256];    //Stores the payload text extracted from the JSON message.
    long long timestamp;    //Stores the timestamp extracted from the JSON message.
    float x;    //Stores the extracted X-coordinate.
    float y;    //Stores the extracted Y-coordinate.

    displayFillScreen(&display, RGB_BLACK);    //Makes the complete LCD background black.

    displayDrawString(&display, font, 20, 90, (uint8_t *)"Waiting for mainframe...", RGB_WHITE);
    //Displays this text while the program is waiting for the first JSON message.

    displayDrawString(&display, font, 100, 220, (uint8_t *)"Message Submodule", RGB_YELLOW);
    //Displays the name of the submodule at the bottom of the LCD.

    printf("Waiting for the mainframe...\n");    //Prints a message in the terminal to show that the program is waiting for input.

    while (1)
    {
        int i = 0;    //Keeps track of the next free position in the input array.
        int brackets = 0;    //Counts opening and closing curly brackets to detect the end of the JSON message.
        int start = 0;    //Shows whether the beginning of the JSON message has already been found.
        int complete = 0;    //Shows whether a complete JSON message has been received.

        while (i < 599)
        {
            char c = uart_recv(UART0);    //Receives one character from the Mainframe through UART0.

            if (start == 0)
            {
                if (c != '{')
                    continue;    //Ignores all received characters until the first opening curly bracket is received.

                start = 1;    //The first '{' marks the beginning of the JSON message.
            }

            input[i++] = c;    //Stores the received character in the input array and then moves to the next position.

            if (c == '{')
                brackets++;    //Increases the bracket counter when an opening curly bracket is received.

            if (c == '}')
                brackets--;    //Decreases the bracket counter when a closing curly bracket is received.

            if (brackets == 0)
            {
                input[i] = '\0';    //Adds the string termination character so input becomes a valid C string.
                complete = 1;    //Marks the JSON message as complete.
                break;    //Stops receiving because the complete JSON message has been received.
            }
        }

        if (complete == 0)
            continue;    //If the JSON was not complete, the program skips it and waits for the next message.

        int parsed = sscanf(input, " { \"ping\" : { \"id\" : \"%31[^\"]\" , \"timestamp_ms\" : %lld , \"payload\" : \"%255[^\"]\" } , \"coordinates\" : { \"X\" : %f , \"Y\" : %f } } ", id, &timestamp, payload, &x, &y);
        //Reads the received JSON string and stores the ID, timestamp, payload, X-coordinate, and Y-coordinate in their variables.

        if (parsed != 5)
            continue;    //If all five values were not extracted correctly, the message is ignored.

        struct packet_t packet;    //Creates one structure that will contain the data that needs to be sent.

        packet.timestamp = timestamp;    //Copies the extracted timestamp into the packet structure.
        strcpy(packet.payload, payload);    //Copies the extracted payload string into the packet structure.
        packet.x = x;    //Copies the extracted X-coordinate into the packet structure.
        packet.y = y;    //Copies the extracted Y-coordinate into the packet structure.

        uint8_t packet_data[3000];    //Creates an array that will store the complete outgoing packet byte by byte.
        int position = 0;    //Keeps track of the next free position inside packet_data.

        memcpy(&packet_data[position], &packet.timestamp, sizeof(packet.timestamp));
        //Copies all bytes of the timestamp into packet_data starting at the current position.

        position += sizeof(packet.timestamp);
        //Moves the current position forward by the number of bytes used by the timestamp.

        int payload_length = (int)strlen(packet.payload);
        //Calculates how many characters are in the payload and stores the result as an int.

        for (int j = 0; j <= payload_length; j++)
        {
            uint8_t current_byte = packet.payload[j];
            //Takes one character from the payload and stores its 8-bit value in current_byte.

            packet_data[position++] = 0;
            //Stores the agreed start bit 0 before the 8 data bits of the current character.

            for (int bit = 0; bit < 8; bit++)
            {
                packet_data[position++] = (current_byte >> bit) & 1;
                //Shifts the current byte to select one bit and stores either 0 or 1 in packet_data.
            }

            packet_data[position++] = 1;
            //Stores the agreed stop bit 1 after the 8 data bits of the current character.
        }

        memcpy(&packet_data[position], &packet.x, sizeof(packet.x));
        //Copies all bytes of the numerical X-coordinate into packet_data.

        position += sizeof(packet.x);
        //Moves the packet position forward by the number of bytes used by X.

        memcpy(&packet_data[position], &packet.y, sizeof(packet.y));
        //Copies all bytes of the numerical Y-coordinate into packet_data.

        position += sizeof(packet.y);
        //Moves the packet position forward by the number of bytes used by Y.

        for (int j = 0; j < position; j++)
        {
            uart_send(UART1, packet_data[j]);
            //Sends one byte from the complete packet through UART1 to the Tracking Submodule on AR2.
        }

        printf("Message: %s | Timestamp: %lld | X: %.2f | Y: %.2f\n", payload, timestamp, x, y);
        //Prints the extracted data in the terminal so the received values can be checked during debugging.

        char line1[80];    //Stores the first text line that will be shown on the LCD.
        char line2[50];    //Stores the second text line that will be shown on the LCD.
        char line3[40];    //Stores the third text line that will be shown on the LCD.
        char line4[40];    //Stores the fourth text line that will be shown on the LCD.

        snprintf(line1, sizeof(line1), "Message: %.18s", payload);
        //Creates the message text for the LCD and limits the displayed payload to 18 characters.

        snprintf(line2, sizeof(line2), "Timestamp: %lld", timestamp);
        //Converts the timestamp value into text and stores it in line2.

        snprintf(line3, sizeof(line3), "X: %.2f", x);
        //Converts the X-coordinate into text with two decimal places and stores it in line3.

        snprintf(line4, sizeof(line4), "Y: %.2f", y);
        //Converts the Y-coordinate into text with two decimal places and stores it in line4.

        displayFillScreen(&display, RGB_BLACK);
        //Clears the complete LCD. This also removes "Waiting for mainframe" after the JSON arrives.

        displayDrawString(&display, font, 5, 30, (uint8_t *)line1, RGB_RED);
        //Displays the received message in red.

        displayDrawString(&display, font, 5, 65, (uint8_t *)line2, RGB_BLUE);
        //Displays the timestamp in blue.

        displayDrawString(&display, font, 5, 100, (uint8_t *)line3, RGB_GREEN);
        //Displays the X-coordinate in green.

        displayDrawString(&display, font, 5, 135, (uint8_t *)line4, RGB_CYAN);
        //Displays the Y-coordinate in cyan.

        displayDrawString(&display, font, 100, 220, (uint8_t *)"Message Submodule", RGB_YELLOW);
        //Displays "Message Submodule" again at the bottom after the waiting screen is cleared.
    }

    return 0;    //Ends the program if the infinite while loop is ever exited.
}
