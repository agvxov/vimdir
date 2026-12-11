require 'etc'

# NOTE:
#  Every invocation which doesnt *have to* be a moist run should be a dry run.
#  Tests require `./vimdir_test_file.vimdir`,
#   therefor they will only succeed on debug builds.
#  Cmdtest does not consider modifying metadata a file change.

# XXX probably signal the thing type in the script name
# Pseudo-editors:
#   faulty_editor.sh : exit with error;
#                       used to validate vimdir aborts when the editor
#                       exits with an error
#   saver.sh         : copy input to a file;
#                       used to validate the entries vimdir outputed
#   replacer.sh      : replace input with our own file;
#                       used to validate the behaviour of vimdir
#                       given an entry file
#   memoryhole.sh    : discard input;
#                       used to XXX
# Pseudo-rm:
#   trash.sh         : rename with .trash postfix;
#                       used to test vimdir correctly invoking custom rm-ers

#  ___          _
# | _ ) __ _ __(_)__
# | _ \/ _` (_-< / _|
# |___/\__,_/__/_\__|
class CMDTEST_basic < Cmdtest::Testcase
  def setup
    ENV['VIMDIRRM'] = ''
  end

  def test_help
    cmd "vimdir -h" do
      exit_zero
      stdout_equal /.+/
    end
  end

  def test_no_color
    cmd "NO_COLOR=1 vimdir -h" do
      exit_zero
      stdout_equal /^[^\e]+$/m
    end
  end

  def test_wrong_arg
    cmd "vimdir -j" do
      exit_nonzero
      stdout_equal /.+/
      stderr_equal /.+/
    end
  end

  def test_missing_folder
    cmd "vimdir -n ./this/directory/does/not/exist/" do
      exit_nonzero
      created_files ["vimdir_test_file.vimdir"]
      stderr_equal /\A.*error.+\n.*notice.+\n\z/
    end
  end

  def test_editor
    import_file "test/saver.sh", "./"

    cmd "EDITOR=./saver.sh vimdir -n ./" do
      exit_zero
      created_files ["output.txt"]
    end
  end

  def test_vimdir_editor
    import_file "test/saver.sh", "./"

    cmd "VIMDIREDITOR=./saver.sh vimdir -n ./" do
      exit_zero
      created_files ["output.txt"]
    end
  end

  def test_editor_fail
    import_file "test/faulty_editor.sh", "./"

    cmd "EDITOR=./faulty_editor.sh vimdir -n ./" do
      exit_nonzero
      created_files ["vimdir_test_file.vimdir"]
      stderr_equal /\A.*error.+\n.*notice.+\n/
    end
  end
end



#  __  __         _ _
# |  \/  |_  _ __| (_)_ _
# | |\/| | || / _` | | '_|
# |_|  |_|\_, \__,_|_|_|
#         |__/
class CMDTEST_mydir < Cmdtest::Testcase
  def setup
    ENV['VIMDIRRM'] = ''
    import_file "test/replacer.sh",   "./"
    import_file "test/saver.sh",      "./"
    import_file "test/memoryhole.sh", "./"
    import_file "test/trash.sh",      "./"
    import_directory "test/mydir/", "./mydir/"
  end

  # XXX
  def test_noop
    cmd "EDITOR=./memoryhole.sh vimdir -n ./mydir/" do
      exit_zero
    end
  end

  def test_swapped_order_noop
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "003\t./mydir/script.sh",
        "002\t./mydir/file.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
    end
  end

  def test_isomorph_path_noop
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "003\t./mydir//script.sh",
        "002\t./mydir////file.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
    end
  end

  def test_contents
    expected = [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "003\t./mydir/script.sh",
    ]

    cmd "EDITOR=./saver.sh vimdir -n ./mydir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", expected
    end
  end

  def test_permission_contents
    expected = [
        "001\t-rw-r--r--\t./mydir/.gitkeep",
        "002\t-rw-r--r--\t./mydir/file.txt",
        "003\t-rwxr-xr-x\t./mydir/script.sh",
    ]

    cmd "EDITOR=./saver.sh vimdir -n -p ./mydir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", expected
    end
  end

  def test_owner_contents
    username  = Etc.getpwuid(1000).name
    groupname = Etc.getgrgid(1000).name
    expected = [
        "001\t#{username}:#{groupname}\t./mydir/.gitkeep",
        "002\t#{username}:#{groupname}\t./mydir/file.txt",
        "003\t#{username}:#{groupname}\t./mydir/script.sh",
    ]

    cmd "EDITOR=./saver.sh vimdir -n -o ./mydir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", expected
    end
  end

  def test_permission_owner_contents
    username  = Etc.getpwuid(1000).name
    groupname = Etc.getgrgid(1000).name
    expected = [
        "001\t-rw-r--r--\t#{username}:#{groupname}\t./mydir/.gitkeep",
        "002\t-rw-r--r--\t#{username}:#{groupname}\t./mydir/file.txt",
        "003\t-rwxr-xr-x\t#{username}:#{groupname}\t./mydir/script.sh",
    ]

    cmd "EDITOR=./saver.sh vimdir -n -p -o ./mydir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", expected
    end
  end

  def test_empty_line
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
    end
  end

  def test_empty_line_whitespace
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "  \t ",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
    end
  end

  def test_comments_line
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "# this is my comment line",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
    end
  end

  def test_comments_line_whitespace
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "\t   # this is my comment line",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
    end
  end

  def test_dry_del
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
      stderr_equal /\A.*delete '.*file.txt'.*\n\z/
    end
  end

  def test_dry_chmod_file
    File.write('target.txt',
      [
        "001\t-rw-r--r--\t./mydir/.gitkeep",
        "002\t-rw-r--r--\t./mydir/file.txt",
        "003\t-rw-r--r--\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n -p ./mydir/" do
      exit_zero
      stderr_equal /\A.*chmod '.*script.sh' \(.+\).*\n\z/
    end
  end

  def test_dry_copy_file
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "002\t./mydir/file2.txt",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_zero
      stderr_equal /\A.*copy.*'.*file2.txt'.*\n\z/
    end
  end

  def test_dry_touch_file
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "003\t./mydir/script.sh",
        "./mydir/new.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./mydir/" do
      exit_nonzero
      created_files ["vimdir_test_file.vimdir"]
      stderr_equal /\A.*touch '.*new.txt'.*\n.*error.+\n.*notice.+\n\z/
    end
  end

  def test_del
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir ./mydir/" do
      exit_zero
      removed_files ["mydir/file.txt"]
    end
  end

  def test_del_custom
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "VIMDIRRM=./trash.sh EDITOR=./replacer.sh vimdir ./mydir/" do
      exit_zero
      created_files ["mydir/file.txt.trash"]
      removed_files ["mydir/file.txt"]
    end
  end

  def test_copy_file
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "002\t./mydir/file2.txt",
        "003\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir ./mydir/" do
      exit_zero
      created_files ["mydir/file2.txt"]
    end
  end

  def test_touch_file
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "003\t./mydir/script.sh",
        "./mydir/new.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir ./mydir/" do
      exit_zero
      created_files ["mydir/new.txt"]
    end
  end

  def test_touch_file_alternative_syntax
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "003\t./mydir/script.sh",
        "000\t./mydir/new.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir ./mydir/" do
      exit_zero
      created_files ["mydir/new.txt"]
    end
  end

  def test_touch_preserves_contents
    File.write('mydir/file.txt', "important content\n")
    File.write('target.txt',
      [
        "001\t./mydir/.gitkeep",
        "002\t./mydir/file.txt",
        "003\t./mydir/script.sh",
        "000\t./mydir/file.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir ./mydir/" do
      exit_zero
      file_equal "mydir/file.txt", "important content\n"
    end
  end

  def test_complex_touch_file
    username  = Etc.getpwuid(1000).name
    groupname = Etc.getgrgid(1000).name
    File.write('target.txt',
      [
        "001\t-rw-r--r--\t#{username}:#{groupname}\t./mydir/.gitkeep",
        "002\t-rw-r--r--\t#{username}:#{groupname}\t./mydir/file.txt",
        "003\t-rwxr-xr-x\t#{username}:#{groupname}\t./mydir/script.sh",
        "-rwxr-xr-x\t#{username}:#{groupname}\t./mydir/new.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -p -o ./mydir/" do
      exit_zero
      created_files ["mydir/new.txt"]
    end
  end

  def test_complex_touch_file_invalid
    username  = Etc.getpwuid(1000).name
    groupname = Etc.getgrgid(1000).name
    File.write('target.txt',
      [
        "001\t-rw-r--r--\t#{username}:#{groupname}\t./mydir/.gitkeep",
        "002\t-rw-r--r--\t#{username}:#{groupname}\t./mydir/file.txt",
        "003\t-rwxr-xr-x\t#{username}:#{groupname}\t./mydir/script.sh",
        "-rwxr-xr-x\tnew.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n -p -o ./mydir/" do
      exit_nonzero
      created_files ["vimdir_test_file.vimdir"]
      stderr_equal /\A.+error.*\n.+notice.*\n\z/
    end
  end

  def test_chmod_file
    File.write('target.txt',
      [
        "001\t-rw-r--r--\t./mydir/.gitkeep",
        "002\t-rw-r--r--\t./mydir/file.txt",
        "003\t-rw-r--r--\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -p ./mydir/" do
      exit_zero
      assert !File.executable?("mydir/script.sh")
    end
  end

  def test_chown_file
    # NOTE: we assume the group `video` exists,
    #        because we have to assume *something*
    username = Etc.getpwuid(1000).name
    File.write('target.txt',
      [
        "001\t#{username}:video\t./mydir/.gitkeep",
        "002\t#{username}:video\t./mydir/file.txt",
        "003\t#{username}:video\t./mydir/script.sh",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -o ./mydir/" do
      exit_zero
      assert Etc.getgrgid(File.stat("mydir/.gitkeep").gid).name  == "video", Etc.getgrgid(File.stat("mydir/.gitkeep").gid)
      assert Etc.getgrgid(File.stat("mydir/file.txt").gid).name  == "video", Etc.getgrgid(File.stat("mydir/.gitkeep").gid)
      assert Etc.getgrgid(File.stat("mydir/script.sh").gid).name == "video", Etc.getgrgid(File.stat("mydir/.gitkeep").gid)
    end
  end
end



#  _  _        _          _    _ _
# | \| |___ __| |_ ___ __| |__| (_)_ _
# | .` / -_|_-<  _/ -_) _` / _` | | '_|
# |_|\_\___/__/\__\___\__,_\__,_|_|_|
class CMDTEST_mynesteddir < Cmdtest::Testcase
  def setup
    ENV['VIMDIRRM'] = ''
    import_file "test/replacer.sh",   "./"
    import_file "test/saver.sh",      "./"
    import_directory "test/mynesteddir/", "./mynesteddir/"
  end

  def test_trailing_slash_included_contents
    cmd "EDITOR=./saver.sh vimdir -n ./mynesteddir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", /^001\t.+nest\/$/
    end
  end

  def test_recursive_contents
    expected = [
        "001\t./mynesteddir/nest/",
        "002\t./mynesteddir/nest/.gitkeep",
    ]

    cmd "EDITOR=./saver.sh vimdir -n -r ./mynesteddir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", expected
    end
  end

  def test_del_dir
    File.write('target.txt',
      [
        # %empty
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -r ./mynesteddir/" do
      exit_zero
      removed_files ["mynesteddir/nest/", "mynesteddir/nest/.gitkeep"]
    end
  end

  def test_mv_dir
    File.write('target.txt',
      [
        "001\t./mynesteddir/",
        "002\t./mynesteddir/.gitkeep",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -r ./mynesteddir/" do
      exit_zero
      removed_files ["mynesteddir/nest/", "mynesteddir/nest/.gitkeep"]
      created_files ["mynesteddir/.gitkeep"]
    end
  end
end



#  ___                      _ _
# / __|_ __ ____ _ _ __  __| (_)_ _
# \__ \ V  V / _` | '_ \/ _` | | '_|
# |___/\_/\_/\__,_| .__/\__,_|_|_|
#                 |_|
class CMDTEST_myswapdir < Cmdtest::Testcase
  def setup
    ENV['VIMDIRRM'] = ''
    import_file "test/replacer.sh", "./"
    import_directory "test/myswapdir/", "./myswapdir/"
  end

  def test_dry_swap
    File.write('target.txt',
      [
        "001\t./myswapdir/file2.txt",
        "002\t./myswapdir/file1.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -n ./myswapdir/" do
      exit_zero
      stderr_equal /.+swap detected.+/
    end
  end

  def test_swap
    File.write('target.txt',
      [
        "001\t./myswapdir/file2.txt",
        "002\t./myswapdir/file1.txt",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir ./myswapdir/" do
      exit_zero
      changed_files ["myswapdir/file1.txt", "myswapdir/file2.txt"]
    end
  end
end



#  ___                      _ _
# / __|_ __  __ _ __ ___ __| (_)_ _
# \__ \ '_ \/ _` / _/ -_) _` | | '_|
# |___/ .__/\__,_\__\___\__,_|_|_|
#     |_|
class CMDTEST_myspacedir < Cmdtest::Testcase
  def setup
    ENV['VIMDIRRM'] = ''
    import_file "test/replacer.sh", "./"
    import_file "test/saver.sh",    "./"
    import_directory "test/myspacedir/", "./myspacedir/"
  end

  def test_space_contents
    expected = [
        "001\t./myspacedir/laptop/",
        "002\t./myspacedir/laptop/with a spacebar",
        "003\t./myspacedir/my space.txt",
        "004\t./myspacedir/space bar/",
        "005\t./myspacedir/space bar/wine",
    ]

    cmd "EDITOR=./saver.sh vimdir -n -r ./myspacedir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", expected
    end
  end

  def test_space_copy
    File.write('target.txt',
      [
        "001\t./myspacedir/laptop/",
        "002\t./myspacedir/laptop/with a spacebar",
        "003\t./myspacedir/my space.txt",
        "003\t./myspacedir/myspace.txt",
        "004\t./myspacedir/space bar/",
        "005\t./myspacedir/space bar/wine",
      ].join("\n")
    )

    cmd "EDITOR=./replacer.sh vimdir -r ./myspacedir/" do
      exit_zero
      created_files ["myspacedir/myspace.txt"]
    end
  end
end



#  ___          __ _        _ _
# | _ \_ _ ___ / _(_)_ ____| (_)_ _
# |  _/ '_/ -_)  _| \ \ / _` | | '_|
# |_| |_| \___|_| |_/_\_\__,_|_|_|
# 
class CMDTEST_myprefixdir < Cmdtest::Testcase
  def setup
    ENV['VIMDIRRM'] = ''
    import_file "test/saver.sh",    "./"
    import_directory "test/myunfortunateprefixdir/", "./myprefixdir/"
  end

  def test_prefix_order
    expected = [
        "001\t./myprefixdir/prefix/",
        "002\t./myprefixdir/prefix/postfix",
        "003\t./myprefixdir/prefix-postfix",
        "004\t./myprefixdir/prefixPostfix",
    ]

    cmd "EDITOR=./saver.sh vimdir -n -r ./myprefixdir/" do
      exit_zero
      created_files ["output.txt"]
      file_equal "output.txt", expected
    end
  end
end
