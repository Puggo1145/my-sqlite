#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

// -------------------------------- ROW --------------------------------
#define COLUMN_USER_NAME_SIZE 32
#define COLUMN_EMAIL_SIZE 255
typedef struct {
  uint32_t id;
  char username[COLUMN_USER_NAME_SIZE];
  char email[COLUMN_EMAIL_SIZE];
} Row;

// copy data into a data structure representing the table
// for now a simpler way: group rows into pages and arrange them as an array
// - store rows in blocks of memory called pages
// - Each page stores at many rows as it can fit
// - Rows are serialized into a compact representation with each page
// - Pages are only allocated as needed
// - Keep fixed-size array of pointers to pages

// the compact representation of a row:
// the layout of a serialized row
#define size_of_attribute(Struct, Attribute) sizeof(((Struct *)0)->Attribute)

const uint32_t ID_SIZE = size_of_attribute(Row, id);
const uint32_t USERNAME_SIZE = size_of_attribute(Row, username);
const uint32_t EMAIL_SIZE = size_of_attribute(Row, email);
const uint32_t ID_OFFSET = 0;
const uint32_t USERNAME_OFFSET = ID_OFFSET + ID_SIZE;
const uint32_t EMAIL_OFFSET = USERNAME_OFFSET + USERNAME_SIZE;
const uint32_t ROW_SIZE = ID_SIZE + USERNAME_SIZE + EMAIL_SIZE;

// convert to and from the compact representation
void serialize_row(Row *source, void *destination) {
  memcpy(destination + ID_OFFSET, &(source->id), ID_SIZE);
  memcpy(destination + USERNAME_OFFSET, &(source->username), USERNAME_SIZE);
  memcpy(destination + EMAIL_OFFSET, &(source->email), EMAIL_SIZE);
}

void deserialize_row(void *source, Row *desitination) {
  memcpy(&(desitination->id), source + ID_OFFSET, ID_SIZE);
  memcpy(&(desitination->username), source + USERNAME_OFFSET, USERNAME_SIZE);
  memcpy(&(desitination->email), source + EMAIL_OFFSET, EMAIL_SIZE);
}

// -------------------------------- Table --------------------------------
const uint32_t PAGE_SIZE = 4096; // size of virtual memory system of most OS
#define TABLE_MAX_PAGES 100
const uint32_t ROWS_PER_PAGE = PAGE_SIZE / ROW_SIZE;
const uint32_t TABLE_MAX_ROWS = TABLE_MAX_PAGES * ROWS_PER_PAGE;

// the Table structure that points to pages of rows and keeps trakc of how many
// rows there are rows should not cross page boundaries
typedef struct {
  void *pages[TABLE_MAX_PAGES];
  uint32_t num_rows;
} Table;

// find the memory space where to read/write a particular row
void *row_slot(Table *table, uint32_t row_num) {
  // find the page where this row belongs to
  uint32_t page_num = row_num / ROWS_PER_PAGE;
  void *page = table->pages[page_num];
  if (page == NULL) {
    // allocate memory only when we try to access page
    page = table->pages[page_num] = malloc(PAGE_SIZE);
  }
  // which slot this row is in this page
  uint32_t row_offset = row_num % ROWS_PER_PAGE;
  // the exact bytes of this row from the beginning of this page
  uint32_t byte_offset = row_offset * ROW_SIZE;
  return page + byte_offset;
}

Table *new_table() {
  Table *table = (Table*)malloc(sizeof(Table));
  table->num_rows = 0;
  // init all the pages in memory for this table
  for (uint32_t i = 0; i < TABLE_MAX_PAGES; i++) {
    table->pages[i] = NULL;
  }
  return table;
}

void free_table(Table *table) {
  // free all pages
  for (int i = 0; table->pages[i]; i++) {
    free(table->pages[i]);
  }
  free(table);
}

// --------------------------- Command Process ----------------------------
typedef struct {
  char *buffer;
  size_t buffer_length;
  // use signed size_t (-1) to represent error if input is not correct
  ssize_t input_length;
} InputBuffer;

InputBuffer *new_input_buffer() {
  InputBuffer *input_buffer = (InputBuffer *)malloc(sizeof(InputBuffer));
  input_buffer->buffer = NULL;
  input_buffer->buffer_length = 0;
  input_buffer->input_length = 0;

  return input_buffer;
}

void print_prompt() { printf("db > "); }

void read_input(InputBuffer *input_buffer) {
  // read line from stream until \n and allocate enough buffer
  ssize_t byted_read =
      getline(&(input_buffer->buffer), &(input_buffer->buffer_length), stdin);
  if (byted_read <= 0) {
    printf("Error reading input\n");
    exit(EXIT_FAILURE);
  }

  // Ignore trailing newline
  input_buffer->input_length = byted_read - 1;
  input_buffer->buffer[byted_read - 1] = 0;
}

void close_input_buffer(InputBuffer *input_buffer) {
  free(input_buffer->buffer);
  free(input_buffer);
}

typedef enum {
  META_COMMAND_SUCCESS,
  META_COMMAND_UNRECOGNIZED_COMMAND,
} MetaCommandResult;

MetaCommandResult do_meta_command(InputBuffer *input_buffer, Table *table) {
  if (strcmp(input_buffer->buffer, ".exit") == 0) {
    close_input_buffer(input_buffer);
    free_table(table);
    exit(EXIT_SUCCESS);
  } else {
    return META_COMMAND_UNRECOGNIZED_COMMAND;
  }
}

// -------------------------------- Statement --------------------------------
typedef enum {
  STATEMENT_INSERT,
  STATEMENT_SELECT,
} StatementType;

// cache the parsed statement information
typedef struct {
  StatementType type;
  Row row_to_insert;
} Statement;

typedef enum {
  PREPARE_SUCCESS,
  PREPARE_SYNTAX_ERROR,
  PREPARE_UNRECOGNIZED_STATEMENT
} PrepareResult;

PrepareResult prepare_statement(InputBuffer *input_buffer,
                                Statement *statement) {
  if (strncmp(input_buffer->buffer, "insert", 6) == 0) {
    statement->type = STATEMENT_INSERT;
    int args_assigned = sscanf(
        input_buffer->buffer, "insert %d %s %s", &(statement->row_to_insert.id),
        statement->row_to_insert.username, statement->row_to_insert.email);
    if (args_assigned < 3) {
      return PREPARE_SYNTAX_ERROR;
    }

    return PREPARE_SUCCESS;
  }
  if (strcmp(input_buffer->buffer, "select") == 0) {
    statement->type = STATEMENT_SELECT;
    return PREPARE_SUCCESS;
  }

  return PREPARE_UNRECOGNIZED_STATEMENT;
}

typedef enum {
  EXECUTE_SUCCESS,
  EXECUTE_TABLE_FULL,
} ExecuteResult;

ExecuteResult execute_insert(Statement *statement, Table *table) {
  if (table->num_rows >= TABLE_MAX_ROWS) {
    return EXECUTE_TABLE_FULL;
  }

  Row *row_to_insert = &(statement->row_to_insert);

  // find a row slot for the current number of rows
  // and insert the serialized row into its memory space
  serialize_row(row_to_insert, row_slot(table, table->num_rows));
  table->num_rows += 1;

  return EXECUTE_SUCCESS;
}

void print_row(Row *row) {
  printf("(%d, %s, %s)\n", row->id, row->username, row->email);
}

ExecuteResult execute_select(Table *table) {
  if (table->num_rows == 0) {
    printf("None\n");
    return EXECUTE_SUCCESS;
  }
  
  Row row;
  for (uint32_t i = 0; i < table->num_rows; i++) {
    // get the serialized row from every page and every row slot
    // and put them into a temp row struct
    deserialize_row(row_slot(table, i), &row);
    print_row(&row);
  }
  return EXECUTE_SUCCESS;
}

ExecuteResult execute_statement(Statement *statement, Table *table) {
  switch (statement->type) {
  case (STATEMENT_INSERT):
    return execute_insert(statement, table);
  case (STATEMENT_SELECT):
    return execute_select(table);
  }
}

int main() {
  Table *table = new_table();
  InputBuffer *input_buffer = new_input_buffer();

  // REPL
  while (true) {
    print_prompt();
    read_input(input_buffer);

    // parse meta command:
    // meta command in sqlite is command starts with '.'
    if (input_buffer->buffer[0] == '.') {
      switch (do_meta_command(input_buffer, table)) {
      case (META_COMMAND_SUCCESS):
        continue;
      case (META_COMMAND_UNRECOGNIZED_COMMAND):
        printf("Unrecognized command '%s'.\n", input_buffer->buffer);
        continue;
      }
    }

    // parse SQL statement
    Statement statement;
    switch (prepare_statement(input_buffer, &statement)) {
    case (PREPARE_SUCCESS):
      break;
    case (PREPARE_SYNTAX_ERROR):
      printf("Syntax error. Could not parse statement.\n");
      continue;
    case (PREPARE_UNRECOGNIZED_STATEMENT):
      printf("Unrecognized keyword at start of '%s'.\n", input_buffer->buffer);
      continue;
    }

    switch (execute_statement(&statement, table)) {
    case (EXECUTE_SUCCESS):
      printf("Executed.\n");
      break;
    case (EXECUTE_TABLE_FULL):
      printf("Error: table full\n");
      break;
    }
  }
}
